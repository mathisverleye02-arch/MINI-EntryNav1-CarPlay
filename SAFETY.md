# Safety and privacy

Start with `bash test.sh` at the repository root. Review optional scripts before running them.

- Keep vehicles parked. No driving tests, flashing, coding or firmware installation are required. Do not copy these experiments onto a head unit.
- Use only your own authorized devices. The optional CarKit probe sends a lab profile. Trusting a computer can grant persistent access to phone data. Decline if you do not want that relationship.
- The USB backend can affect a live connection when integrated with hardware. The offline suite uses fixtures. Run guest init code only inside its isolated disposable VM.
- Never submit raw logs, captures, identifiers, VINs, signing identities, pairing records, credentials, certificates, proprietary firmware or vendor libraries. Review the full staged diff and file list before committing. Ignore rules are incomplete by design.
- Keep secrets out of public issues. If a credential is exposed, revoke it promptly and contact the maintainer privately.
