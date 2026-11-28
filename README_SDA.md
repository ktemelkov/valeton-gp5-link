# Software Delivery Agents

Six GitHub Copilot workspace agents for taking a software idea from product definition through verified implementation. The framework is prompt-based: no service, dependencies, or plugin installation is required beyond a compatible Copilot client.

The human is the **Business Owner**: an experienced software-development partner who can be consulted at any level. Agents should communicate precisely, state uncertainty plainly, and bring consequential gaps or decisions to the Owner without skipping their own analysis. See the [delivery protocol](.github/delivery-protocol.md#work-with-the-business-owner).

## Get started in VS Code

1. Open a workspace containing these files. To adopt the framework in an existing project, copy [the agent definitions](.github/agents), [the delivery protocol](.github/delivery-protocol.md), and [the shared templates](.github/templates) into that project's `.github` folder, preserving their relative paths. For project-specific context, adapt the [repository instructions template](.github/templates/copilot-instructions.md) into `.github/copilot-instructions.md`; optionally adapt the [project brief template](.github/templates/project-brief.md) into `PROJECT_BRIEF.md`.
2. Select the **Copilot** harness. Run **Chat: Open Customizations** and check that all six workspace agents are listed under **Agents**.
3. Pick the role that owns the next decision. Attach the request and relevant approved artifacts, or give their paths and revisions. The table gives starter prompts.
4. Review the result. To continue, select the receiving role and pass it the [handoff](.github/delivery-protocol.md#handoff-contract), including each material artifact's exact revision and approval status. Start a fresh chat for independent QA or security review. The receiving role checks the cited versions and required approvals before proceeding. This workflow does not depend on handoff buttons or subagent support.

| Select | Owns | Example first request |
| --- | --- | --- |
| [Product Manager](.github/agents/product-manager.agent.md) | User outcomes, feature requirements, MVP, delivery phases, and Statement of Work | "Help me define the MVP for scheduled CSV exports. Challenge the idea before writing requirements." |
| [System Architect](.github/agents/system-architect.agent.md) | End-to-end solution, external boundaries, system requirements, integrations, and migration | "From this product brief, assess whether to reuse our existing scheduler. Cite evidence and identify decisions we still owe." |
| [Software Architect](.github/agents/software-architect.agent.md) | Components, interfaces, software requirements, algorithms, and build/test handoffs | "Turn the approved system requirements into an implementable design. Include failure behavior and QA acceptance scenarios." |
| [Software Engineer](.github/agents/software-engineer.agent.md) | Implementation, unit tests, debugging, performance, and code documentation | "Implement the approved work package. Preserve public behavior outside its scope and report the checks you ran." |
| [QA Specialist](.github/agents/qa-specialist.agent.md) | Risk-based test selection, independent verification, and defect routing | "Test this revision against the acceptance criteria. Explain why each selected suite is relevant and report what's unverified." |
| [Security Specialist](.github/agents/security-specialist.agent.md) | Defensive review of requirements, design, code, and mitigations | "Review this design and diff for authorization and data-boundary failures. Cite evidence and recommend fixes without changing files." |

Use the smallest subset that fits the risk: an obvious implementation fix can start with the engineer. For new products, integrations, migrations, or work with material unknowns, follow the [Research and Requirements workflow](.github/delivery-protocol.md#research-and-requirements) and its readiness checks before implementation. Involve QA when regressions or acceptance gaps matter, and follow the [security review workflow](.github/delivery-protocol.md#security-review-and-risk-disposition) when security-sensitive controls or boundaries change. The [delivery protocol](.github/delivery-protocol.md) defines routing, approval points, and the handoff format. For material cross-role work, use the shared [requirements](.github/templates/requirements.md), [architecture decision](.github/templates/architecture-decision.md), and [verification](.github/templates/verification.md) templates to trace outcomes through code changes to test evidence.

For material product work, use the [product outcomes and prioritization workflow](.github/delivery-protocol.md#product-outcomes-and-prioritization) to decide what to ship first and assess the result after delivery.

If company policy requires a Statement of Work, follow the [SoW workflow](.github/delivery-protocol.md#statement-of-work). Link to the approved revision in the company document system rather than duplicating it here.

For changes that cross systems or teams, follow the [system architecture workflow](.github/delivery-protocol.md#system-architecture). For material changes within the software, follow the [software architecture and design workflow](.github/delivery-protocol.md#software-architecture-and-design) before handing off to Engineering and QA.

When a change affects users, integrators, or operators, follow the [documentation workflow](.github/delivery-protocol.md#documentation) to scope, update, and verify the affected guidance with the change.

Use the [software development workflow](.github/delivery-protocol.md#software-development) to take an approved change from a known baseline to a reviewable candidate. For material changes, follow the [testing and verification workflow](.github/delivery-protocol.md#testing-and-verification) to plan required checks before implementation and verify the exact candidate before delivery.

The context templates are starters, not facts about your project. Replace placeholders with evidence-backed details, remove irrelevant sections, and link to authoritative documents. Keep instructions short and stable; maintain the brief only when it saves agents from repeatedly rediscovering verified context.

## Try a handoff

Give the Product Manager this fictional brief: "Regional managers need a scheduled inventory CSV. It must not include another region's data. We don't know retention or whether email delivery is allowed."

- **Product to system:** look for testable requirements, a proposed MVP and exclusions, and named decisions for retention and delivery. A proposal is not an approval.
- **System to software:** for the exercise, supply an explicit human decision: use authenticated downloads only, retain exports for seven days, and keep the existing region permissions. Expect the system design to state identity and storage boundaries, failure behavior, and measurable requirements. Supply any real integration details separately; missing evidence must remain visible.
- **Software to engineering and QA:** expect interface contracts, a diagram matching those contracts, and separate build/test instructions. For instance, an approved region-isolation requirement should trace to a system control, a software authorization check at download, and a QA scenario where a user from a different region receives no data.
- **QA and security:** check that QA distinguishes test plans from executed tests, and that Security reports evidence, impact, remediation, and verification without producing offensive material or editing source.

Before relying on the agents for release work, repeat the exercise in your harness and inspect the actual replies, tool activity, and workspace changes. Prompts guide behavior; they do not enforce permissions or guarantee correct, secure, or bug-free results.

After changing the delivery protocol or a participating agent, verify consequential handoffs with the full current protocol in the intended Copilot harness.

## Enforcement and repository controls

This repository includes a [`CODEOWNERS`](.github/CODEOWNERS) review assignment, but does not include the framework's CI check or its tests. See the [repository governance guide](.github/repository-governance.md) for the branch rules and release approvals to configure on the hosting platform. `CODEOWNERS` alone does **not** enable protected branches, require approval, or gate releases; verify those controls in repository settings before relying on them.

See the [VS Code custom agent reference](https://code.visualstudio.com/docs/agents/reference/custom-agent-file-reference) for discovery, harness differences, and troubleshooting.
