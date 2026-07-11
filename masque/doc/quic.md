## What is QUIC?

QUIC (Quick UDP Internet Connections) is a modern transport layer network protocol originally designed by Google and later standardized by the IETF. It was built to replace TCP, fixing decades-old performance bottlenecks while retaining TCP's reliability.

The easiest way to understand QUIC is that it **takes the speed and flexibility of UDP, builds reliable delivery mechanisms on top of it, and bakes TLS 1.3 encryption directly into the protocol.**

Unlike traditional setups where your connection goes through a stack of separate layers (IP -> TCP -> TLS -> HTTP), QUIC combines the transport handshake and the security handshake into a single round trip.

---

## Can NNG use QUIC?

**Yes.** NNG (Nanomsg Next Gen) natively supports QUIC as a transport layer.

It does this via a dedicated transport implementation (typically utilizing an underlying QUIC library like Microsoft's `msquic`). In NNG, you can use it by specifying the `quic://` scheme in your socket URLs (e.g., `quic://127.0.0.1:4433`), allowing NNG's core scalability protocols (like Request/Reply, Pub/Sub, or Pipeline) to run directly over QUIC streams.

---

## What is the benefit of using QUIC with NNG?

If you are already using NNG over IPC or raw TCP, moving to QUIC provides massive advantages, particularly for distributed applications running over WANs (Wide Area Networks), cellular connections, or unreliable internet links.

### 1. Eliminating Head-of-Line Blocking

In standard NNG over TCP (`tcp://`), all data flows through a single, rigid stream. If you are multiplexing multiple channels or sending independent messages, and *one* packet is lost over the wire, TCP freezes the entire pipeline. Every other message must wait in line until that lost packet is retransmitted.

QUIC features **native multi-streaming**. NNG can map different message streams or scalability conversations to separate QUIC streams. If packet loss occurs on one stream, **it only blocks that specific stream.** The rest of your NNG messages continue to deliver at maximum speed without interruption.

### 2. Built-In Transport-Layer Security (TLS 1.3)

To secure raw TCP in NNG, you typically have to layer it with the TLS transport (`tls://`), which requires configuring a separate TLS library, handling multiple distinct handshakes, and dealing with extra processing overhead.

* QUIC has **mandatory encryption** baked right into its core specification.
* By using `quic://`, your NNG traffic is encrypted by default with TLS 1.3 semantics, preventing eavesdropping and tampering with lower handshake latency than TCP+TLS.

### 3. Near-Instant Connection Handshakes

Establishing a secure connection over TCP requires a multi-step dance: the TCP 3-way handshake (`SYN`, `SYN-ACK`, `ACK`), followed by the multi-step TLS handshake. This requires multiple round-trips (RTT) between nodes before NNG can send a single byte of application data.

QUIC cuts this down dramatically:

* **1-RTT Handshake:** For brand new connections, QUIC combines transport and cryptographic negotiation into a single round trip.
* **0-RTT Resumption:** If an NNG node has connected to a peer previously, it can start sending encrypted application data on the *very first packet* of a re-established connection.

### 4. Seamless Connection Migration (Roaming)

A massive headache for distributed software (like edge computing nodes or mobile daemons using NNG) is network roaming. Under TCP, a connection is bound strictly to a 4-tuple: `(Source IP, Source Port, Destination IP, Destination Port)`. If your edge device switches from Wi-Fi to a 4G/5G cellular network, its IP changes, the TCP socket breaks, and NNG has to tear down and reconnect the socket.

QUIC uncouples the connection from the IP address using a unique **Connection ID**. If an NNG client's IP changes:

* The client simply sends a packet from the new IP containing the existing Connection ID.
* The NNG server recognizes the ID and continues the conversation seamlessly.
* The connection never drops, and data keeps flowing without a re-handshake.

### Summary of when to use it

If your NNG application runs entirely on a single machine, stick to `ipc://` for raw performance. If it runs on a tightly controlled, high-speed local network, `tcp://` is perfectly efficient. But if your NNG nodes need to talk securely across the open internet, fluctuating cellular connections, or complex cloud environments, `quic://` offers vastly superior resilience, security, and recovery speeds.
