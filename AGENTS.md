# Repository development instructions

- Follow PROJECT.md for product and architecture decisions and ROADMAP.md for milestone order. Keep changes within the requested scope.
- Use C++23 and RAII. Prefer values and unique ownership where practical. Use shared ownership when lifetimes genuinely require it. Keep HTTP handling in controllers, business rules and transactions in services, and SQL in repositories. Keep blocking work off Drogon event-loop threads.
- Use typed errors and explicit boundary validation. Translate failures into the documented HTTP responses and keep internal database and configuration details out of public errors.
- Bind all SQL values as parameters and choose dynamic identifiers and sort expressions from fixed allowlists. Add forward migrations for schema changes and preserve applied migrations. Keep status and history writes atomic and preserve version checking across all application mutations.
- Read configuration from environment variables or mounted secrets. Keep credentials, tokens, and private application content out of Git, logs, and fixtures. Use synthetic test data.
- Once the build is scaffolded, configure and build with the checked-in CMake presets. Run backend checks through CTest and use npm ci for frontend dependencies. Verify database changes against PostgreSQL. Run affected checks before handoff and report any checks blocked by the environment.
