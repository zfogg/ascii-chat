#!/bin/sh

# CMake's launcher slot expects a program that receives the compiler as argv[1].
# This wrapper deliberately forwards directly, allowing isolated builds to
# bypass a host ccache installation without changing compiler selection.
exec "$@"
