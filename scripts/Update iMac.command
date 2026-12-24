#!/bin/bash
# Double-click on the Mac to update monitorOS on the iMac over Thunderbolt.
# One-time setup: run scripts/install-ssh on the iMac.
ssh -t imac monitoros-update
echo; read -r -p "Done. Press Enter to close."
