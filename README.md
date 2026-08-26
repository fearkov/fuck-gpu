# GPU Viewer

A lightweight, local Linux GPU information viewer written in C++ with a native GTK4 desktop GUI.

## Run

```bash
make
./gpu-viewer
```

The desktop window refreshes every five seconds and can also be refreshed manually. The original local web server remains available with `g++ -std=c++20 -O2 -Wall -Wextra server.cpp -o gpu-server && ./gpu-server`.

The viewer reads DRM adapter data from `/sys/class/drm` and enriches it with `lspci` when that command is installed. It does not send telemetry or require elevated privileges.