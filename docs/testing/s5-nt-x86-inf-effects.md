# S5 nt-x86 INF reconciliation and withdrawal boundaries

MSVC6 built and ran these host fixtures. The native fixture uses
SetupAPI, registry and catalog doubles and uses files in its build
directory for the Windows 2000 INF and PNF. The APPLY fixtures use
the fake system and reload its durable state after process loss.

- Publication refuses a source outside the named private intent
  directory before calling SetupAPI. A successful API result with
  an unusable OEM component remains a conflict even when the
  completion callback returns OK. Recovery rejects a matching
  candidate when the inventory also contains another new OEM INF.
- A present-pass match prevents an absence result when the
  all-class enumeration omitted that instance.
- The withdrawal fixture reads the nonpresent instance's typed
  InfPath through its exact driver key. It refuses malformed
  evidence and a consumer that appears while the before-image
  callback runs. The Windows 2000 version double exercises SP3
  refusal and both SP4 export outcomes. With an export, the call
  names oem74.cat. The fixture exercises catalog failure, INF
  reappearance during catalog retirement and preservation of
  oem75.cat. The XP double checks flags zero.
- The APPLY fixtures expose an undeclared device after
  publication, across restart and during inverse withdrawal.
  The journal remains active, the device survives, and a
  repeated recovery leaves the unresolved effect in place.

The publication scope, returned component, inventory ambiguity,
present-pass disagreement, typed consumer evidence, Windows 2000
withdrawal and post-backup recheck assertions failed against the
earlier adapter. The earlier APPLY path failed three assertions
after publication and two after restart. Removing the inverse
membership check causes two failures. With the checks enabled the
focused APPLY fixture reports 978 checks and zero failures.

The production port still holds dependent writes. Private source
creation, SetupAPI log attribution, durable receipt and backup
storage, complete binding and shared-reference evidence and native
inverse attribution remain S5 host work. Retail qualification
remains open under record 0011 section 7.6.8.
