# Repository governance baseline

Repository files describe and check policy; they cannot turn on GitHub repository settings by themselves. A repository administrator must configure and verify the platform controls below. Until then, do not claim that changes require review or that releases are gated.

## Permissions

- Grant repository access using least privilege; use teams for routine access and keep administration limited.
- Keep Actions' default workflow token read-only; add permissions only when a reviewed workflow requires them.
- Review third-party Actions, pinning, secrets, and environment access before adding workflows that write, publish, or deploy.

## Pull requests and branch protection

On the hosting platform, create a ruleset for the default branch and enforce it for administrators as well as contributors. Configure:

- Require changes through a pull request; disallow force pushes and branch deletion.
- Require at least one approval and code-owner approval. This repository assigns `@ktemelkov` in [CODEOWNERS](CODEOWNERS); confirm the account is a repository collaborator eligible to review.
- Dismiss stale approvals when new commits are pushed and require review conversations to be resolved.
- Require relevant status checks once they have been configured and verified.
- Do not configure routine bypass actors. If an emergency bypass is necessary, limit it to trusted administrators and record its use and follow-up review.

These are platform settings, not repository-enforced until an administrator enables and verifies them. Recheck the required check name after workflow changes.

## Test requirements

The framework validation workflow and its tests are not included in this repository. Configure appropriate checks for the firmware before requiring them for merges; select tests according to changed behavior and risk, and do not weaken or skip a failing check to obtain a green result.

## Release approvals

Follow [release and operations ownership](delivery-protocol.md#release-and-operations-ownership). Record the named human release owner, their approval of the exact candidate and target environment, and the authorized operator or controlled pipeline and its accountable human before production changes. The release owner coordinates the response if the release fails; platform permissions and environment gates still apply.

This repository currently has no build or deployment workflow, so it does not define a release environment. When a deployable product is added:

- Define separate protected environments for meaningful release stages, especially production.
- Configure required reviewers and permitted deployment branches/tags in the hosting platform's environment settings. Do not rely on a workflow's `environment:` declaration alone to require approval.
- Scope deployment credentials to the environment and grant write permissions only to the job that needs them.
- Keep release approval distinct from code review where practical; record the approved artifact/revision and deployment result.

In a test pull request, confirm separately that a missing approval and a failing required check each block merge. In a protected non-production environment, confirm that a release action cannot execute without its required approval before relying on those controls for production.
