# Project brief: <project name>

Purpose: <One sentence on the user/problem and intended outcome>
Owner: <Business Owner>
Production release owner (if applicable): <Named human designated by the Business Owner; link to release record if maintained there>
Last verified: <YYYY-MM-DD; revision or commit if available>
Status: <Active | Discovery | Maintenance | Archived>

## Verified context

| Area | Current understanding | Evidence / authoritative link | Verified |
| --- | --- | --- | --- |
| Users and product | <Known users and approved outcomes; separate hypotheses> | <Requirements, issue, or product source> | <date / revision> |
| System boundary | <What this system owns; important external dependencies> | <Architecture doc, diagram, or ADR> | <date / revision> |
| Stack and runtime | <Languages, frameworks, runtime, deployment> | <Manifests, config, deployment docs> | <date / revision> |
| Data and security | <Important data classes, trust boundaries, auth model> | <Approved design or policy> | <date / revision> |
| Operations | <Environments, observability, support, recovery> | <Runbook or operational source> | <date / revision> |

## Repository map

- Entry points: <paths>
- Core modules: <paths and responsibilities>
- Tests: <paths>
- Instructions: <links to repository instructions and relevant scoped instructions>

## Standard checks

- Tests: `<exact command>`
- Lint / format: `<exact command>`
- Build / type-check: `<exact command>`

## Authoritative decisions

| Topic | Decision / status | Source of truth |
| --- | --- | --- |
| <Topic> | <Accepted / Proposed / Superseded; short summary> | <ADR, requirement, issue, or policy link> |

## Open questions and constraints

- <Unknown or assumption; impact; decision owner or evidence needed>
- <Known constraint that materially affects design or delivery>

Keep this brief short and update it when its verified context changes. Link to authoritative artifacts instead of copying them. Label unverified claims as hypotheses or unknowns; do not turn a proposal into an accepted decision.
