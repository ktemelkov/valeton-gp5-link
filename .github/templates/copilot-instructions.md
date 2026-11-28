# Repository instructions

- Read `PROJECT_BRIEF.md` if present, then verify relevant facts against the current code, configuration, tests, and linked decisions. Treat the brief as an index, not authority.
- Follow approved requirements and accepted architecture decisions. If they conflict with the code or each other, report the evidence and ask the Business Owner before making a consequential choice.
- Match nearby conventions. Make the smallest complete change; avoid unrelated refactors and new dependencies without a demonstrated need.
- For code changes, add focused tests and run the relevant checks listed below. Report exact commands, outcomes, and anything not run.
- Do not commit secrets. Validate untrusted input, enforce authorization at the owning boundary, and handle errors explicitly.
- Before finishing, inspect the diff for scope, behavior, security, and documentation impact.

## Project checks

- Tests: `<command>`
- Lint / format: `<command>`
- Build / type-check: `<command>`
