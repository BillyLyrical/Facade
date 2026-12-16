#!/bin/sh
# Generate a demo self-signed TLS cert/key for QUIC into $FACADE_HOME/certs/.
# NOT for production — see facade/doc/network.md non-claims.
set -e
HOME_DIR="${FACADE_HOME:-$HOME/.facade}"
CERT_DIR="$HOME_DIR/certs"
mkdir -p "$CERT_DIR"
if [ -f "$CERT_DIR/cert.pem" ] && [ -f "$CERT_DIR/key.pem" ]; then
	echo "certs already present: $CERT_DIR/{cert,key}.pem"
	exit 0
fi
openssl req -x509 -newkey rsa:2048 -nodes -sha256 -days 365 \
	-keyout "$CERT_DIR/key.pem" \
	-out "$CERT_DIR/cert.pem" \
	-subj "/CN=facade-demo" \
	-addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
echo "wrote $CERT_DIR/cert.pem and key.pem (demo only)"
