#!/bin/bash
set -e

# Generate SSH key if not provided via build secret
if [ ! -f /acds/key ]; then
	echo "Generating SSH private key..."
	ssh-keygen -t ed25519 -f /acds/key -N "" -C "ascii-chat-discovery-service"
	chmod 600 /acds/key
fi

# Run the ascii-chat binary with provided arguments
exec /usr/local/bin/ascii-chat "$@"
