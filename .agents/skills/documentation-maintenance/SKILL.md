---
name: documentation-maintenance
description: Keep Kinetiqo Trainer documentation synchronized with every implementation change. Use after any source, test, build, packaging, integration, or workflow change and before committing.
---

# Documentation maintenance skill

## Mandatory trigger

Use this skill whenever changing application code, tests, build configuration,
packaging, CI workflows, integrations, persistence, sensor behavior or user
visible behavior. Documentation review is part of the implementation, not an
optional cleanup task.

## Required workflow

1. **Inspect the actual implementation.** Read the changed code and relevant
   callers, models, tests and configuration. Do not infer behavior from an old
   concept document or commit message.
2. **Identify affected documentation.**
   - `README.md`: product scope, supported platforms and top-level features.
   - `docs/USAGE.md`: user-visible setup, behavior, permissions, limitations
     and recovery instructions.
   - `docs/WORKOUT_CONTROL.md`: workout engine, trainer commands, cadence and
     power coaching.
   - `docs/GARMIN_UNOFFICIAL_UPLOAD.md`: Garmin auth/upload behavior, risks,
     privacy and validation.
   - `docs/BUILDING.md`: dependencies, build/test/release and CI behavior.
   - `concepts/*.md`: architecture and future platform proposals. Clearly
     separate current implementation from proposed work.
3. **Update documentation in the same change set.** Do not leave contradictory
   claims such as "not implemented" when a feature is wired, or claim a
   capability merely because a class exists. Describe actual prerequisites,
   platform differences, failure states and validation limits.
4. **Preserve security accuracy.** Never document secrets, real tokens,
   credentials or private user data. State honestly whether storage is OS
   backed or application-level, and whether an integration is official or
   reverse-engineered.
5. **Validate links and change coverage.** Run:
   `python3 scripts/check_documentation.py --base <base-commit> --head HEAD`
   The script checks local Markdown links and requires documentation changes
   whenever implementation paths change. Fix every reported issue.
6. **Review the rendered Markdown.** Check headings, tables, code fences,
   relative links and that the document does not contradict another current
   guide. Search for old feature names/status claims in README, docs and
   concepts when a feature's architecture changes.
7. **Commit documentation with the implementation.** A code-only commit is
   incomplete unless the agent has verified that the repository's documentation
   gate is satisfied by the complete PR/push diff. Keep feature commits
   logically separated; documentation can be included in the corresponding
   feature commit or a clearly linked documentation commit.

## Completion checklist

- [ ] Implementation and tests inspected, not just the diff summary.
- [ ] User-facing docs updated where behavior or setup changed.
- [ ] Architecture/concept docs updated where boundaries or future plans changed.
- [ ] Implemented, unverified, unsupported and proposed behavior are clearly
      distinguished.
- [ ] Security, privacy, permissions and compatibility caveats are accurate.
- [ ] Local Markdown links pass the validation script.
- [ ] Documentation validation passes on the full branch/PR diff.
