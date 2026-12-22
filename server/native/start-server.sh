#!/bin/sh
# Starts the Iraklia server for the local network and the internet. Options: ./iraklia-server --help
cd "$(dirname "$0")" && exec ./iraklia-server --host 0.0.0.0 "$@"
