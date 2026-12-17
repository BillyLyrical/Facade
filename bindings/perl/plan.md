# Perl binding — LLM/dev notes

## Audience

Agents extending `bindings/perl`. Humans: [`README.md`](README.md).

## Shape

| File | Role |
|------|------|
| `lib/Facade/Bind.xs` | XS glue → `libfacade-bind` |
| `lib/Facade/Bind.pm` | `Facade::Bind`; `XSLoader`; exports `Bind` |
| `Makefile.PL` / `Makefile` | build (old `Makefile.old` is stale) |
| `t/test_bind.pl` | tests |

Generated `lib/Facade/Bind.c` / `.so` are build artifacts (see root
`.gitignore` — `bindings/perl/lib/Facade/Bind.c` is ignored).

## Invariants

Parent [`../plan.md`](../plan.md): wire framing, NULL → `undef`, direct face
path after handoff.

## Callbacks

XS trampolines into Perl coderefs; avoid leaking SVs across disconnect;
`eval` errors in callbacks must not longjmp out of the C poll loop
(catch and log).

## Tests

`tools/test.sh perl` if wired; else `prove` / `perl t/test_bind.pl` from
`bindings/perl`.
