#!/bin/sh
# The signing team for the builds and deploys of ios/: RS_IOS_TEAM or LP_IOS_TEAM, else the first team of the account
# signed in to Xcode (Settings > Accounts), else the team of the first Apple Development certificate in the keychain.
t=${RS_IOS_TEAM:-${LP_IOS_TEAM:-}}
if [ -n "$t" ]; then echo "$t"; exit 0; fi
t=$(defaults export com.apple.dt.Xcode - 2>/dev/null | python3 -I -c 'import plistlib,sys
try:
    d = plistlib.loads(sys.stdin.buffer.read()).get("IDEProvisioningTeamByIdentifier", {})
    print(next((t["teamID"] for ts in d.values() for t in ts if t.get("teamID")), ""))
except Exception:
    print("")')
# (the team is the certificate subject's OU: the ID in brackets in its name is the person's, not the team's)
if [ -z "$t" ]; then
  n=$(security find-identity -v -p codesigning | sed -n 's/.*"\(Apple Development: [^"]*\)".*/\1/p' | head -1)
  [ -z "$n" ] || t=$(security find-certificate -c "$n" -p | openssl x509 -noout -subject |
    sed -n 's/.*OU *= *\([A-Z0-9]*\).*/\1/p')
fi
echo "$t"
