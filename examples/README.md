# Executable paper examples

Programs `01` through `05` implement Whitepaper sections 3.1 through 3.5.
See [the demo instructions](../demos/README.md) for adaptations, expected output,
and verification at each optimization level.

```bash
build-backend/vyoma -O2 -o /tmp/access examples/01_ground_access.vy
/tmp/access
bash demos/run.sh build-backend/vyoma
```
