# CI notes

| Format | Validator in CI | Status |
| --- | --- | --- |
| AU (v2) | `auval -strict -v aufx Smd1 Smdl` | Passes |
| VST3 | pluginval, strictness 5 | Passes |
| CLAP | clap-validator 0.4.1 (`validate`) | Added in M4a; result in the macOS job |
| AU (v2) | pluginval | Not run: on GitHub-hosted macOS runners pluginval reports "No types found" for the ad-hoc signed component, both in and out of process, although `auval -a` lists it. To re-check on a real Mac or once builds are Developer ID signed. |
| AUv3 | none yet | Registering an app extension needs the container app to be launched and signed; planned together with signing in M6. Manual check in Logic Pro until then. |

## When the macOS job fails without running

GitHub's hosted macOS arm64 runners are sometimes short of capacity. A job that waits about 15 minutes
without getting one is cancelled with "The job was not acquired by Runner of type hosted", before any
step has run. That says nothing about the code. `retry-unstarted.yml` re-runs such jobs automatically,
at most twice; a job that ran and failed is never re-run, so a red result after a real run is real.
