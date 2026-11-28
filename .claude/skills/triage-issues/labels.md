# WWIV issue labels

The label set the triage skill applies. Use only these labels. If none fits, say so in the
report instead of inventing a label.

## Rules

- **Type:** exactly one of `bug`, `enhancement`, `question`, `documentation`.
- **Area:** at least one `area:` label. Use more only when the fix really spans areas.
- **Platform:** add a `platform:` label only when the problem is specific to that
  platform. Most issues have none.
- **Status:** at most one `status:` label. Remove `status: needs-triage` once triaged.
- **Priority:** only `priority: high`, for crashes, data loss, security, or anything that
  breaks logging in, posting or networking for every sysop. Everything else has no
  priority label.
- **Resolution labels** (`duplicate`, `wontfix`, `status: not-reproducible`) go on an
  issue only when it is being closed. Proposing to close needs the maintainer's OK.
- `good first issue`: small, self-contained, testable without a running BBS or network.
- `help wanted`: the maintainer would welcome an outside PR.

## Type (GitHub defaults)

| Label | Use for |
|---|---|
| `bug` | Something that used to work, or that is documented to work, doesn't |
| `enhancement` | New feature or change in behavior |
| `question` | A usage or setup question, not a defect |
| `documentation` | Docs, help files, or in-BBS text |
| `duplicate` | Same as another issue (link it in the closing comment) |
| `wontfix` | Won't be done (say why in the closing comment) |
| `good first issue` | Good for a new contributor |
| `help wanted` | Outside PRs welcome |

## Area (`area:`)

| Label | Code | Use for |
|---|---|---|
| `area: bbs` | `bbs/`, `common/` | The BBS itself: menus, messages, email, chains, user experience |
| `area: wwivnet` | `network/`, `network1-3/`, `net_core/`, `sdk/net/` | WWIVnet: network1/2/3, routing, packets, the `network` dispatcher |
| `area: ftn` | `networkf/`, `networkt/`, `binkp/`, `sdk/fido/` | FidoNet/FTN, BinkP, netmail, echomail, TIC |
| `area: wwivd` | `wwivd/` | Telnet/SSH daemon, launching nodes, connections |
| `area: wwivconfig` | `wwivconfig/` | Sysop configuration program |
| `area: wwivutil` | `wwivutil/` | wwivutil command-line tool |
| `area: fsed` | `fsed/`, `wwivfsed/` | Full-screen editor and external editors |
| `area: qwk` | `bbs/qwk/` | QWK offline mail |
| `area: files` | `sdk/files/`, `bbs/xfer*`, `bbs/prot/` | File areas and transfer protocols |
| `area: core` | `core/`, `localui/`, `local_io/` | Platform utilities, local console |
| `area: sdk` | `sdk/` | Data model and on-disk formats |
| `area: wwivbasic` | `wwivbasic/`, `bbs/basic/` | BASIC scripting |
| `area: build` | `CMakeLists.txt`, `builds/`, `.github/`, `install/` | Build, CI, vcpkg, packaging, installer |

## Platform (`platform:`)

| Label | Use for |
|---|---|
| `platform: windows` | Windows only (32-bit x86 build) |
| `platform: linux` | Linux only, including ARM and Raspberry Pi |
| `platform: os/2` | OS/2 only |

## Status (`status:`)

| Label | Use for |
|---|---|
| `status: needs-triage` | New and not yet triaged (added by the issue templates) |
| `status: needs-info` | Waiting on the reporter for details or to test a fix |
| `status: confirmed` | Reproduced, or the cause is clearly understood |
| `status: not-reproducible` | Couldn't reproduce; closing unless more information arrives |

## Priority

| Label | Use for |
|---|---|
| `priority: high` | Crash, data loss, security, or a core feature broken for everyone |
