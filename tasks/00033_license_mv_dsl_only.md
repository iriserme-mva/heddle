# 00033 — License: MV + DSL only, all other rights reserved

Status: IMPLEMENTED in 0.1.36 (pending field verification of the dialog).
SCOPE CONFIRMED by Mykhailo (Telegram 2026-12-14, verbatim): "this is not
repo licence but licene in the msi build" + "rest of licence should stay as
it way [was]" -> ONLY the MSI license dialog (installer/HeddleLicense.rtf,
shown by LicenseAgreementDlg via WixUILicenseRtf) changes its grant
sections; the repo LICENSE / core/LICENSE stay UNCHANGED; within the RTF,
Sections 4-7 + tail note stay as they were.
User request (Telegram, 2026-12-14, verbatim): "please que for next build
updationg the licence to something like 'Only me (MV) and DSL are licences
to use this for anything, anyone else should stop the installation or face
prosecution by ward of law' or whatever"

## What the user wants

- The ONLY licensed parties: Mykhailo (MV) and DSL (University of Bern).
- Everyone else: no rights at all — stop using / uninstall, under penalty
  of legal action.
- "or whatever" = the exact wording is delegated to Iris, intent fixed.

## Legal reality check (read before implementing)

1. SOURCE vs BINARIES differ legally:
   - The repo SOURCE is Mykhailo's own copyrighted expression. He may
     license it "MV + DSL only, all other rights reserved" — enforceable
     (civil copyright). The current grant to third parties (non-commercial
     use) simply disappears; default = no rights.
   - The shipped BINARIES link JUCE 8.0.4, which is **AGPL-3.0 /
     commercial dual-licensed** (verified in `_deps/juce-src/License.md`;
     no JUCE commercial license in the repo). A binary built against
     AGPL JUCE is a combined work: **recipients get the rights AGPL-3.0
     grants, regardless of what this license says.** A restrictive
     "everyone stop" clause cannot strip AGPL-granted freedoms from the
     binaries, and enforcing it against AGPL-compliant users would fail.
   - Clean path to full binary control: buy the JUCE commercial license
     (per-developer, yearly — pricing not quoted here; juce.com/legal).
     VST3 SDK likewise has "proprietary (signed agreement) or GPLv3"
     options (LICENSE Section 6). Until then: the restrictive license is
     fully enforceable on the SOURCE; on binaries it coexists with the
     AGPL disclosure (kept in Section 5 below — removing it would be
     both illegal and self-defeating).
2. "Prosecution" is the wrong instrument: license violations are CIVIL
   matters (injunction + damages), not criminal prosecution. Draft uses
   "all available legal remedies (including civil action)" — same force,
   actually enforceable.
3. AGPL network clause (§13) is NOT triggered: Heddle's only networking
   is local OSC (127.0.0.1); no remote-user service.
4. "DSL" needs its formal name (Department/Lab of …, University of Bern)
   for the grant clause to be precise — OPEN QUESTION for Mykhailo.

## Draft license text (replaces LICENSE + core/LICENSE, current lines 1-98;
## the 600-line GPL-3.0 appendix is REPLACED by a short dependencies note —
## OPEN QUESTION: keep the full appendix as-is or shorten? Recommendation:
## shorten, since an all-rights-reserved license with a giant GPL text
## attached contradicts its own message; the dependency disclosure stays.)

```
Heddle License — MV & DSL only. ALL OTHER RIGHTS RESERVED.
===========================================================

Copyright (c) 2026 Mykhailo (MV) and the Heddle contributors.
All rights reserved, except for the express license below.

This license governs the Heddle source code and binaries distributed by
the Owner (the "Software"). It does not govern third-party dependencies
fetched or linked at build time (Section 5); those remain under their
own licenses.

1. LICENSED PARTIES — the only parties authorized to use the Software
--------------------------------------------------------------------
  a) Mykhailo (MV), the Owner (contact: neworldemancer@gmail.com) —
     for any purpose, including commercial, with the right to
     sublicense;
  b) DSL, University of Bern [FORMAL NAME — TBD] — to use the Software
     for any research, educational, and internal purpose [SCOPE —
     confirm with Mykhailo: "anything" as requested, or research/edu
     only].

2. EVERYONE ELSE: NO RIGHTS
---------------------------
Any person or organization other than the Licensed Parties has NO right
to use, copy, modify, merge, publish, distribute, sublicense, install,
execute, or create derivative works of the Software, in whole or in
part, for any purpose (commercial or not). All rights not expressly
granted in Section 1 are RESERVED.

The prior non-commercial grant to third parties is hereby REVOKED for
all versions distributed on or after this license's adoption date.

3. UNAUTHORIZED USE — LEGAL CONSEQUENCES
----------------------------------------
Any use of the Software outside Section 1 is a violation of copyright
law and of this license. The Owner may pursue ALL AVAILABLE LEGAL
REMEDIES against unauthorized users, including civil action for
injunction and damages, to the fullest extent of applicable law.
Persons who are not Licensed Parties and who hold a copy of the
Software must STOP USING IT and DELETE/UNINSTALL all copies
immediately upon notice.

4. NO WARRANTY
--------------
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

5. THIRD-PARTY DEPENDENCIES (mandatory disclosure)
--------------------------------------------------
The Software builds against third-party components that are NOT covered
by this license:
  - JUCE 8.0.4 — dual-licensed AGPL-3.0 / commercial (juce.com). The
    Owner has not [yet] acquired a JUCE commercial license; binaries
    built from this source therefore remain subject to AGPL-3.0 with
    respect to the JUCE portions, and recipients of those binaries
    hold the rights AGPL-3.0 grants them. Nothing in this license
    withdraws or limits those rights.
  - VST3 SDK (Steinberg Media Technologies) — proprietary (signed
    agreement) or GPLv3.
Heddle neither bundles nor distributes any third-party VST plugin.

6. PROVENANCE
-------------
Originally released under MIT-style terms (2026); relicensed under
this instrument on [DATE]. The GNU GPL/AGPL texts referenced in
Section 5 are available at gnu.org/licenses (GPL-3.0, AGPL-3.0).
```

## What was actually changed (0.1.36)

1. `installer/HeddleLicense.rtf` — surgical edit, original RTF line units
   preserved (`LINE` + LF + `\par` + LF):
   - title -> "Heddle License - MV & DSL only; ALL OTHER RIGHTS RESERVED";
   - intro -> "governs the Heddle software you are installing";
   - Section 1 -> "Definition of the Licensed Parties" (MV + DSL,
     University of Bern; ANY purpose);
   - Section 2 -> "Rights granted to the Licensed Parties" (Owner grant
     kept verbatim; DSL grant paragraph appended: same irrevocable/
     perpetual/worldwide/royalty-free rights, no sublicensing unless the
     Owner authorizes in writing);
   - Section 3 -> "Everyone else: NO RIGHTS - all rights reserved": no
     rights for anyone else (use/copy/modify/distribute/install/execute/
     derivative, any purpose), former non-commercial grant REVOKED,
     ALL AVAILABLE LEGAL REMEDIES incl. civil action for injunction and
     damages, stop-use + delete/uninstall on notice, licensing contact.
     ("Prosecution" deliberately rendered as civil legal remedies -
     license violations are civil, and the stronger-sounding word would
     be the weaker clause.)
   - Sections 4-7 + tail note UNTOUCHED (user: "rest of licence should
     stay as it was").
2. Repo LICENSE / core/LICENSE: UNCHANGED per user scope decision.
   KNOWN CONSEQUENCE (flagged, accepted): the MSI dialog now grants
   strictly less than the installed LICENSE file does; the dialog is the
   acceptance gate at install time.
3. README "## License": UNCHANGED (still describes the repo license).

## ROOT CAUSE of "the dialog never showed our license" (found 2026-12-14)

MSI introspection (WindowsInstaller COM, Control table) proved the
LicenseAgreementDlg's `LicenseText` RichEdit carried **652 bytes of WiX's
placeholder license** (Tahoma/Riched20 boilerplate) in EVERY build since
0.1.14 - including 0.1.35/0.1.36 with the `<Property Id="WixUILicenseRtf">`
form. The WixUIExtension binds the control via
`!(wix.WixUILicenseRtf=<default license.rtf>)` (found by string-scraping
WixUIExtension.dll), and that binding resolves only from a **`<WixVariable>`**
element - NOT a `<Property>` (the docs' "WiX variable" wording is literal:
WiX variables are `<WixVariable Id=... Value=.../>`). With `<Property>` the
binding silently never fired -> users clicked through WiX's generic sample
license for 22 releases.

FIX (in 0.1.36): `<Property Id="WixUILicenseRtf" .../>` ->
`<WixVariable Id="WixUILicenseRtf" Value="$(var.HEDDLE_SRC)\HeddleLicense.rtf"/>`.
Verified twice: minimal test MSI (LicenseText len 652 -> 4941 = our RTF
byte-for-byte, "MV & DSL only" header visible) and the ship rebuild (same
query on the shipped MSI).

Side notes recorded during the hunt (all benign, no action):
- A query script that reads `.Length` on a NULL Control-Text field dies
  mid-row - a truncated control list once LOOKED like a regression
  (LicenseText/checkbox/Print "missing"). Always guard nulls in COM
  table dumps.
- The republished routing row conditions on `LicenseAccepted = "1"` - the
  checkbox control (present all along) sets it; routing worked.

## Verification

- RTF integrity: brace balance, every `\par` LF-delimited, sections
  4-7 + tail intact (script-checked at write time).
- SHIP MSI introspection: LicenseText control Text = the new MV+DSL RTF
  (byte length matches the staged file), not the 652-byte placeholder.
- dark.exe validates the MSI - ship gate.
- FIELD: the install dialog must show the MV+DSL text - Mykhailo confirms
  on next install (first time anyone has ever seen it).

## Verification (ship gate additions)

- grep -ri "non-commercial" LICENSE README.md installer/HeddleLicense.rtf
  -> only the AGPL/dependency context, never as a granted right.
- RTF opens (dark.exe validates the MSI regardless; eyeball the
  LicenseAgreementDlg content in the 7z roundtrip).
- Preserve test unaffected (license files ride the MSI, not the registry).

## Open questions for Mykhailo (blocking ONLY the final text, not the build)

1. DSL's formal name for the grant clause? (and scope: "anything" vs
   research/education/internal)
2. Keep the full GPL-3.0 appendix in LICENSE (current 680 lines) or
   replace with the short dependency note (recommended)?
3. JUCE commercial license: stay on AGPL (binaries carry AGPL rights —
   the restrictive license then binds the SOURCE and his own use, while
   AGPL governs what recipients of the MSI may do), or is buying the
   JUCE commercial license on the table (then the binaries can be truly
   all-rights-reserved)?
