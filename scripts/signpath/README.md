# Windows release signing

**Draft. Do not enable production.** Foundation onboarding still needs an accepted invitation,
a submitter in the correct organization, a test run and Foundation review.
The trial account and its self-signed certificate cannot establish that evidence.

## One-time setup

1. Use the approved ascii-chat [OSS] organization. Confirm its ID matches the repository variable
   SIGNPATH_ORGANIZATION_ID and the allowlist in request.py. Never substitute the free trial.
2. Link the project to https://github.com/zfogg/ascii-chat and GitHub.com as the trusted
   build system. Install the SignPath GitHub App for this repository as required by
   [origin verification](https://docs.signpath.io/trusted-build-systems/github).
   Require Foundation pipeline checks, GitHub-hosted builds from the protected release
   tag on master, the reviewed release.yml and a passing malware scan. Review each
   workflow change and all dependencies with Foundation before enabling signing.
3. Configure [windows.xml](windows.xml) as `windows-release`. The ZIP passed to the
   connector is the immutable GitHub artifact. Do not wrap it again. The CLI and DLL
   have the CLI product version. The DLL file version follows the separate lib/v tag.
   The SDK ZIP keeps the static library and adds bin/asciichat.dll and lib/asciichat.lib.
   WiX packages AMD64 only. ARM64 skips generated completions.
4. Assign GitHub Actions as submitter only. No interactive login, approval or admin
   rights. Keep Zachary Fogg's interactive account as the designated approver.
   Require one independent human approval for release-signing, subject to Foundation
   rules. Use test-signing with the supplied self-signed certificate first.
   Verify the policy and configuration slugs in the portal before running.
5. Replace SIGNPATH_API_TOKEN with the OSS CI token via protected stdin.
   Never run with tracing or print the value. Existing PUSHOVER_TOKEN and PUSHOVER_USER
   are the application and personal keys. SignPath email is the fallback.
   Set SIGNPATH_PROJECT to the verified slug, SIGNPATH_POLICY to test-signing,
   and SIGNPATH_THUMBPRINT to the certificate's uppercase SHA-1 thumbprint without
   separators. Leave SIGNPATH_PRODUCTION_THUMBPRINT unset during testing.
6. Validate the protected annotated tag against its peeled master commit and run both
   tests below. Never publish test output. Only after Foundation issues a public
   certificate should both thumbprint variables identify the public certificate and
   the policy change to release-signing. Keep tag protection and master review enabled.

## Operations

The tag push starts the builds. Inspect the sign job summary for the request ID.
An approval alert links to the authenticated portal. Approve only there. Check the
repository, commit, tag, run, configuration, malware results and aggregate artifact.
A delivery error is reported without repeating a possibly successful POST.
Never retry an ambiguous submission. Reconcile the original in SignPath by verified
build URL and artifact digest first. Rerunning signing is disabled.

Completion during the 1,800-second window continues automatically. A pending request
at the deadline creates a deferred signing-record. Keep all original release-*,
unsigned-windows and signing-record artifacts for 60 days. Service or repository
retention limits can shorten this. After approval, use

```sh
gh workflow run complete-release.yml --repo zfogg/ascii-chat -f tag=v0.16.126
```

A pending response leaves the release unpublished. Dispatch again after completion.
If originals expire, a tag changes, verification fails, or a release already exists,
stop and investigate. Never overwrite, retag, re-sign or rebuild in the resume path.
Review GitHub artifact retention and SignPath retention before each release.

Only verified production inputs reach publication. Chocolatey installs use the signed
PowerShell files from the same request and adjacent packages.json populated with the
final ZIP hashes. The website deploy requires an exact signed release of the current
installer source and compares the live bytes. A standalone installer edit needs a
new reviewed signing run before deployment.

## Verification and Foundation review

Run `python -m unittest discover -s scripts/signpath` and actionlint. These checks
simulate status changes. They do not establish trusted origin or certificate validity.
For live proof use two different authorized test tags and the supplied test policy.
Allow the first request to complete immediately. For the second, coordinate a real
approval hold beyond 30 minutes if permitted. Record the deferred checkpoint, approve
in the portal, then resume the same request. Do not weaken a policy or fake a delay.

### Unsent handoff for Phillip

Foundation review remains pending. Before sending, attach both run URLs, the
annotated tag objects and commits, SignPath request URLs, verified repository and
build origins, test certificate thumbprint, artifact digests, per-file Windows
verification logs, and the resume record showing unchanged inputs. Include the
[code signing policy](https://github.com/zfogg/ascii-chat#code-signing-policy)
and the reviewed workflow and XML revisions. Obtain maintainer review before
requesting a production certificate.
