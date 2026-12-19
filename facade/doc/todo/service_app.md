# Service App Proposal

> Status: PARKED — Committee to thrash out semantics before implementation.
> Supersedes `inter_app_comms.md` (deleted) for the capability-sharing case.
> That doc proposed arbitrary app-to-app comms with a new wire surface; it was
> excised from code (zero consumers, stale addressing, namespace chaos risk).
> Service apps are the manageable alternative: named services, signal-pair
> contracts, no new opcodes, existing routing. The Narrow and Medium tiers
> need no Committee — they're just apps responding to signals. The Expanded
> tier (discovery, chaining, ACL) is where semantics must be settled first.

## What is a Service App?

A service app is a long-running facade app that provides capabilities to other
apps. Unlike regular apps (which own a UI window), service apps may run
headless or with minimal UI, and respond to requests from other apps via
signal-based IPC through facaded.

```
App A ──signal──▶ facaded ──signal──▶ Service App
App A ◀──signal── facaded ◀──signal── Service App
```

## Vision Tiers

### Narrow: File Picker Service

A file picker that other apps can invoke. App sends `"pick_file"` signal,
service opens native dialog, sends result back.

```
App sends: signal "pick_file" { mode: "open", filter: "*.face" }
Service sends: signal "file_picked" { path: "/home/user/file.face" }
```

**Scope:**
- Single-purpose service
- Headless by default (dialog is modal per-app)
- One signal pair: `pick_file` ↔ `file_picked`
- Configurable filters and modes

**Use case:** Any app that needs file selection without implementing
native file dialogs.

---

### Medium: System Services

Multiple services running under facaded, each providing a specific capability.

**Potential services:**

| Service | Signals | Description |
|---------|---------|-------------|
| filepicker | pick_file → file_picked | Native file dialogs |
| clipboard | clip_read → clip_data, clip_write | System clipboard access |
| notifications | notify_send → notify_ack | Desktop notifications |
| theming | theme_get → theme_data, theme_set | System theme query/change |
| tray | tray_add, tray_remove | System tray icons |

**Scope:**
- Each service is a separate facade app
- Services register with `[prefs] service = filepicker, clipboard, ...`
- Apps request services via signal through facaded
- Services may be singletons (one instance serves all apps)

**Use case:** Shared OS-level capabilities that multiple apps need.

---

### Expanded: Service Mesh

A full service mesh where apps can discover, register, and compose services.
Services can call other services, creating workflows.

```
App A → filepicker → clipboard → notification
                     (copy path)  (notify user)
```

**Scope:**
- Service discovery via STATE_SERVICES query
- Service capability introspection (what signals does it support?)
- Service chaining (app requests workflow, orchestrator executes)
- Service versioning and compatibility checks
- Access control per-service (which apps can call which services)

**Use case:** Complex multi-app workflows, system-level integration,
enterprise automation.

---

## Security Analysis

### Threat Model

1. **Malicious app requests dangerous service** — An app sends `pick_file`
   with a path traversal filter to read `/etc/passwd`
2. **Spoofed service** — A malicious app registers as "filepicker" and
   intercepts file requests
3. **Privilege escalation** — Service accesses resources the requesting
   app shouldn't have access to
4. **Data leakage** — Service sends file contents to unauthorized recipient
5. **Service crash/flood** — Malicious app floods service with requests

### Security Controls

| Threat | Narrow | Medium | Expanded |
|--------|--------|--------|----------|
| Malicious file access | OS sandbox, no path traversal | Same + per-service ACL | Same + capability tokens |
| Spoofed service | Facaded validates service name | Service signing/registry | Service identity verification |
| Privilege escalation | Service runs as user | Per-service sandboxing | Mandatory access control |
| Data leakage | Signal routing via facaded only | Encrypted signals | End-to-end encryption |
| Request flood | Rate limiting per-app | Priority queues | Resource quotas |

### Key Security Principle

**Services must not trust requesting apps.** Each service must:
1. Validate all inputs (path filters, signal payloads)
2. Enforce its own access policy (not rely on facaded's admin check)
3. Run with minimal privileges (don't access files beyond its scope)
4. Log all operations for audit trail

### facaded's Role

facaded provides the transport layer but does NOT enforce service-specific
security. The filepicker service decides what files are accessible, not
facaded. This keeps facaded simple and services independently auditable.

### Recommended Controls for v0.1

1. **Service name registry** — Only apps in `[prefs] service` can claim
   service names (same as admin allowlist pattern)
2. **Input validation** — Services must validate signal payloads
3. **No path traversal** — Filepicker rejects `..` in paths
4. **Rate limiting** — Max N requests per second per app
5. **Audit logging** — Log all service requests with app name

---

## Comparison: Widget vs Service

| Aspect | Widget (FilePicker) | Service (FilePicker) |
|--------|---------------------|----------------------|
| Implementation | Per-face (GTK, Qt) | One app, all faces |
| Latency | Direct (no IPC hop) | Extra IPC round-trip |
| Reusability | Per-face | Cross-app, cross-face |
| Security | Face sandbox | Service sandbox |
| Complexity | Low (just another widget) | Medium (protocol, lifecycle) |
| Discovery | Blueprint declares widget | App must know service name |
| Error handling | Widget signals error | Service signals error |

**Recommendation:** Start with widget (WIDGET_FILEPICKER). Add service
layer later if cross-app file picking becomes a real need.

---

## Implementation Roadmap

### v0.1: Widget only
- Add WIDGET_FILEPICKER opcode
- Implement in veneer (GTK FileChooserDialog)
- Add filter/mode/title properties
- App uses it like any other widget

### v0.2: Basic service support
- Define service registration protocol
- Add STATE_SERVICES query
- Implement filepicker as first service app
- Add service request/response signal protocol

### v0.3: Service mesh
- Service discovery and capability query
- Service chaining
- Access control per-service
- Rate limiting and audit logging

---

## Open Questions

1. Should services run in the same process as facaded, or as separate apps?
   - Separate apps (current proposal) = isolation but IPC overhead
   - Same process = fast but no isolation

2. How does a service handle multiple concurrent requests?
   - Queue and process sequentially
   - Fork per-request (like inetd)
   - Async with request IDs

3. Should facaded route service signals, or should services connect directly?
   - Via facaded = central control, audit trail
   - Direct = lower latency, but facaded can't enforce policy

4. What happens when a service crashes mid-request?
   - facaded sends error to requesting app
   - Service restarts automatically
   - Request is retried or failed

5. Should services be able to decline requests?
   - Yes, services can reject requests they don't want to handle
   - This keeps services independent and auditable
