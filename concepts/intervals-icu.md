# Kinetiqo Trainer — Intervals.icu Integration Concept

> **Document type:** Implementation-ready product, UX and technical specification  
> **Target repository:** `lhotakj/kinetiqo-trainer`  
> **Target branch:** `main`  
> **Status:** Proposed — implementation not started  
> **Primary objective:** Add Intervals.icu as an independent, opt-in destination for completed Kinetiqo Trainer activities, using the official Intervals.icu OAuth/API integration. The integration must fit the existing Strava and Garmin provider architecture without coupling their credentials, preferences, queues or upload states.

---

## 1. Executive summary

Kinetiqo Trainer should support uploading completed indoor cycling activities to [Intervals.icu](https://intervals.icu/) alongside the existing Strava and Garmin Connect integrations.

Intervals.icu is an endurance-training analytics platform. It can analyse power, heart rate, cadence, intervals, training load and longer-term performance trends. Kinetiqo's value is to create high-quality recorded workout data; Intervals.icu provides a specialist destination for training analysis. Kinetiqo must remain useful without an Intervals.icu account or network access.

The first delivery is deliberately **one-way activity export**:

1. The athlete connects their Intervals.icu account using OAuth 2.0.
2. The athlete explicitly accepts the Intervals.icu data-transfer disclosure.
3. The athlete enables automatic upload, or manually uploads an individual activity.
4. Kinetiqo uses its existing FIT exporter to produce the completed activity file.
5. Kinetiqo uploads that FIT file to Intervals.icu through its documented REST API.
6. Kinetiqo persists a provider-specific upload result and displays it beside the existing Garmin and Strava states.

Do not implement automatic import of Intervals.icu activities, Garmin data, Strava data, wellness data, planned workouts or coaching data in this first phase. Those are separate product decisions requiring additional OAuth scopes, data-protection review and explicit requirements.

### 1.1 Product principles

- **Local-first:** Save the activity in Kinetiqo before any network operation. A failed upload must never lose or block the local activity.
- **Opt-in:** No activity is transferred until the user connects the provider, accepts its disclosure and enables auto-upload or explicitly requests a manual upload.
- **Provider independence:** Disconnecting Intervals.icu must not affect Garmin or Strava.
- **Shared activity source:** Reuse the canonical Kinetiqo `RecordedActivity` and `FitExporter`; do not create a second recording or FIT implementation.
- **Independent state:** Persist separate Intervals.icu preferences, credentials and per-activity upload state.
- **Consistent UX:** Reuse the existing Integrations screen, activity indicators, retry actions, queue semantics, result feedback and provider-specific consent pattern.
- **Honest status:** Distinguish local queueing, HTTP acceptance, provider processing and confirmed upload. Never show “Uploaded” merely because the HTTP request returned success if the API indicates asynchronous processing.
- **No provider mirroring:** Do not read Strava-origin or Garmin-origin activity data from Intervals.icu and re-export it. The initial integration only sends Kinetiqo-originated activities.

---

## 2. Existing Kinetiqo integration baseline

The current repository already contains independent Garmin and Strava integrations. This concept extends that architecture; it is not a replacement or rewrite.

### 2.1 Existing provider behavior

| Concern | Strava | Garmin Connect | Intervals.icu target |
|---|---|---|---|
| Provider API | Official Strava API v3 | Unofficial Garmin Connect private endpoints in current implementation | Official Intervals.icu REST API |
| Authentication | OAuth 2.0 authorization code, loopback callback, state validation | Garmin SSO/session flow, MFA continuation and token exchange | OAuth 2.0 authorization code flow |
| User app credentials | User's own Strava Client ID and Client Secret | Current unofficial flow does not use a public partner OAuth client | Kinetiqo OAuth application Client ID and Client Secret, registered/approved with Intervals.icu |
| Upload format | FIT multipart upload | FIT upload | FIT multipart upload |
| Auto-upload | Optional | Optional | Optional |
| Manual upload/re-upload | Yes | Yes | Yes |
| Per-activity state | Independent persisted state | Independent persisted state | Independent persisted state |
| Privacy | Requests private visibility when configured and verifies where supported | Requests private visibility where supported | Do not assume a FIT upload parameter can force Intervals.icu visibility; use documented API behavior only |
| Token lifecycle | Refresh-token rotation | Provider-specific session/token refresh | OAuth token expiry/refresh as documented by Intervals.icu |
| Disconnect | Clears Strava credentials/state as designed; does not delete remote activities | Clears Garmin credentials/session; does not delete remote activities | Revoke app authorization where supported, clear local credentials; do not delete remote activities |

### 2.2 Existing classes and responsibilities to follow

The current architecture described in `concepts/garmin-upload.md` and `docs/STRAVA_API.md` includes:

- `MainWindow` owns the provider services and connects them to Integrations, Activities, activity result and activity-completion events.
- `FitExporter::encodeActivity()` creates the shared in-memory FIT payload; `writeFile()` uses the same encoder for local export.
- `StravaSyncService` and `GarminSyncService` serialize uploads and persist independent provider state.
- `WorkoutRepository` persists provider preferences, encrypted credential bundles and per-activity upload state.
- Provider-specific clients own authentication, HTTP requests, response interpretation and retry policy.
- Activities list rows show separate provider indicators and manual upload/re-upload actions.

The implementation should introduce the corresponding Intervals.icu classes and repository methods, while avoiding a generic abstraction that erases provider-specific behavior. A small shared interface or common queue utility is acceptable only if it preserves independent state, error semantics and authentication lifecycles.

### 2.3 Source-of-truth boundary

Kinetiqo is authoritative for the local recorded activity and its FIT export. Intervals.icu is a destination and analytics platform.

- Kinetiqo's local activity ID is stable and is the value to use as the Intervals.icu `external_id`.
- The provider's returned activity ID is stored separately.
- A provider upload failure must not change the local activity's recording status.
- Editing/deleting the local activity after upload must not silently edit/delete the remote activity.
- Disconnecting a provider must not delete uploaded activities from that provider.

---

## 3. Intervals.icu API and access model

### 3.1 Official documentation

Use the current official documentation as the authority at implementation time:

- [Intervals.icu Open API](https://www.intervals.icu/features/open-api/)
- [API reference](https://intervals.icu/api-docs.html)
- [OAuth support announcement and flow notes](https://forum.intervals.icu/t/intervals-icu-oauth-support/2759)
- [API Integration Cookbook](https://forum.intervals.icu/t/intervals-icu-api-integration-cookbook/80090)
- [API Terms and Developer Guidelines](https://www.intervals.icu/api-terms/)

API behavior, scopes, registration requirements, token fields, rate limits and response schemas can change. Verify the current API reference and terms before coding; do not treat examples in this concept as a substitute for the live OpenAPI specification.

### 3.2 Multi-user application requirements

Kinetiqo Trainer is distributed to multiple athletes. It must use an approved OAuth application, not ask every user to paste a personal API key.

- Apply/register Kinetiqo as an Intervals.icu OAuth application.
- Configure the exact redirect URI(s) used by the desktop client.
- Obtain the OAuth Client ID and Client Secret through the application owner/admin process.
- Complete any Intervals.icu review/approval required before public authorization can work.
- Store the client secret only in the application configuration appropriate for a distributed desktop app. Never commit it to Git or embed a reusable confidential secret in a public binary.
- Confirm with Intervals.icu whether this native desktop client should be registered as a public/native client and which exact token exchange and PKCE requirements apply. Do not invent PKCE support or assume a confidential secret can be safely hidden in a distributed binary.
- If the provider requires a confidential client secret, use a small Kinetiqo-controlled token broker/backend rather than shipping that secret in the client. The broker must not proxy arbitrary API access and must have a documented security/privacy design.

**Important distinction:** A personal Intervals.icu API key using HTTP Basic authentication is suitable for personal scripts and owner-only development. It is not the production authentication model for a multi-user Kinetiqo application. Do not add a generic “paste API key” field to the end-user Integrations UI.

### 3.3 OAuth scopes

The first phase should request the minimum permission needed to upload completed activities: `ACTIVITY:WRITE` (which includes read access according to the provider's scope model).

Do not request `WELLNESS`, `CALENDAR`, `LIBRARY`, `SETTINGS` or `CHATS` for Phase 1. Do not request broader scopes “for future use”. Add scopes only alongside a separately specified feature and user-facing explanation.

The authorization UI must display the actual requested permissions in plain language before redirecting. If the returned grant does not include the required activity write permission, treat authorization as incomplete and do not enable uploads.

### 3.4 OAuth authorization flow

Implement the flow using Qt networking and the same user experience patterns as Strava:

1. User opens **Settings → Integrations → Intervals.icu** and selects **Connect**.
2. Confirm that the mandatory Intervals.icu disclosure has been accepted. If not, show the disclosure and require explicit acceptance.
3. Generate a cryptographically secure, unpredictable `state` value for this attempt. If the current provider's OAuth requirements support PKCE for native clients, generate a verifier and S256 challenge and use them.
4. Start a loopback callback listener on an available localhost port, or use the exact registered redirect URI configured for the OAuth application. Do not assume an unregistered port/path is accepted in production.
5. Open the provider authorization URL in the system browser using `QDesktopServices::openUrl()`.
6. Include the registered `client_id`, exact `redirect_uri`, requested scope and `state`; include PKCE parameters only when supported/required by the current official spec and registered client type.
7. Receive the callback and validate `state` using constant-time comparison where practical.
8. Handle provider-denied authorization, missing code, malformed callback, timeout, user cancellation and port collision as explicit errors.
9. Exchange the authorization code at the documented token endpoint using the exact current request encoding and required fields.
10. Validate the token response, expiry, token type and granted scope. Do not log access tokens or refresh tokens.
11. Fetch the authenticated athlete/profile identity using the documented endpoint if supported by the granted scope. Store only the minimum identity fields required to display “Connected as …”.
12. Persist the credential bundle atomically and verify it can be read back before reporting the connection as complete.
13. Clear transient authorization code, verifier and state from memory after completion.
14. Show a connected state and enable upload controls.

Do not guess token endpoint paths, token request fields, response property names or revocation behavior. Derive these from the current official OAuth documentation/OpenAPI schema during implementation and add fixtures for the actual schema.

### 3.5 Token lifecycle

- Store token expiry as an absolute UTC timestamp, calculated from the provider's returned expiry duration.
- Refresh before expiry with a small safety margin (for example 60 seconds), not after a known-expired token has already caused multiple failures.
- Serialize refresh operations: concurrent requests must share one in-flight refresh rather than racing with the same refresh token.
- If refresh rotates the refresh token, persist the new refresh token before another request can use the old one.
- Handle one explicit 401 by refreshing once and retrying the affected safe operation once.
- Do not automatically retry an upload after an ambiguous network failure: the provider may already have accepted the file. Reconcile first (see Section 8).
- Treat 403 as an authorization/scope/account restriction, not as token expiry.
- On invalid_grant or equivalent permanent refresh failure, mark the connection as requiring reauthorization and stop automatic uploads.
- Never display tokens, authorization codes, client secrets or full Authorization headers in logs, diagnostics, crash reports or UI.

### 3.6 Disconnect and revocation

When the user selects **Disconnect**:

1. Confirm the action, explaining that Kinetiqo will stop future uploads.
2. Attempt the documented provider token-revocation/disconnect endpoint if one exists and is supported for this OAuth client.
3. Regardless of revocation network outcome, clear local tokens and in-memory authenticated state after the user confirms.
4. Preserve local activities and upload history for diagnostics, but mark remote actions unavailable.
5. Do not delete activities already uploaded to Intervals.icu.
6. Do not alter Garmin or Strava credentials, preferences or upload states.
7. Require a fresh authorization before another upload.

If provider revocation fails due to network unavailability, report that local credentials were cleared and remote authorization may need to be revoked from Intervals.icu account settings. Do not claim remote revocation succeeded unless confirmed.

---

## 4. FIT activity upload

### 4.1 Endpoint and request

The documented API pattern for completed activity upload is:

```http
POST https://intervals.icu/api/v1/athlete/0/activities
Authorization: Bearer <access_token>
Content-Type: multipart/form-data; boundary=<generated-boundary>
```

The `0` athlete identifier means the athlete associated with the authenticated OAuth token. Use this documented convention unless the current API reference specifies a different route for the registered OAuth application.

The multipart body contains a file field named `file` with the FIT payload. Optional query parameters include a human-readable `name`, `description` and `external_id`; verify the current API schema before relying on any optional field.

Illustrative curl request (not production code):

```bash
curl -X POST \
  -H "Authorization: Bearer $INTERVALS_ACCESS_TOKEN" \
  -F "file=@activity.fit" \
  "https://intervals.icu/api/v1/athlete/0/activities?name=Kinetiqo%20-%20Indoor%20Ride&external_id=kinetiqo-12345"
```

The C++ implementation must use `QNetworkAccessManager` and `QHttpMultiPart` (or an equivalent Qt 6 network implementation already used in the project). Do not shell out to curl in the application.

### 4.2 FIT payload source

Reuse `FitExporter::encodeActivity(const RecordedActivity &, QString *error)`.

- The upload must use the exact same canonical FIT encoding as local FIT export.
- Do not create an Intervals-specific FIT exporter.
- Do not re-sample, smooth or rewrite recorded telemetry for upload.
- Do not replace missing telemetry with fabricated values.
- Preserve timestamps, elapsed-time gaps, power, heart rate, cadence, speed/distance when available, laps and session metadata.
- Preserve RR interval/HRV data when the existing exporter supports it and the source recording contains it.
- Ensure sport/sub-sport metadata identifies indoor cycling accurately.
- Validate the resulting payload before enqueueing: non-empty, valid FIT header/data length, correct FIT CRC, expected activity/session messages and reasonable timestamp range.
- If the shared encoder reports an error, fail the provider attempt without changing the saved activity.

Use an in-memory `QByteArray` where practical. If the HTTP stack requires a temporary file, create it in the application's private temporary directory, use a collision-resistant filename, restrict permissions where supported and delete it on completion/cancellation/crash recovery.

### 4.3 Activity metadata

Suggested upload name:

`Kinetiqo — <workout name>`

Suggested description should be short and useful, for example:

`Recorded with Kinetiqo Trainer. Workout: <workout name>.`

Do not include sensitive profile data, internal database paths, device serial numbers, tokens, or arbitrary local notes unless the user has explicitly opted in to sending them.

Use a stable external identifier:

`kinetiqo:<local-activity-id>`

If the API's external_id field expects a different format, adapt to the documented constraint while keeping it deterministic and unique. Do not use a random ID per retry. The same local activity must always produce the same external ID.

Configure an activity URL template for Kinetiqo only if the Intervals.icu application settings support it and the format is verified. It should deep-link back to the corresponding Kinetiqo activity using the stable local ID. Do not invent a URL scheme; if Kinetiqo has no registered deep-link handler, omit the template.

### 4.4 Upload response and processing

The client must inspect the real response schema and classify outcomes:

- Immediate successful activity response: store the provider activity ID if returned and mark uploaded only when the response semantics confirm creation.
- Accepted/pending processing response: store any upload/job identifier and poll only if the API documentation says processing is asynchronous and defines a status endpoint.
- Validation error: mark failed/permanent with a user-readable reason.
- Duplicate response: treat as an idempotent result only when the API confirms the file/activity already exists or its documented duplicate behavior is clear.
- Rate limit: defer using `Retry-After` and the provider's rate-limit headers.
- Authentication failure: refresh/re-authorize according to Section 3.
- Ambiguous timeout/disconnect after request transmission: mark `outcome_unknown` and reconcile before retrying.

Do not copy Strava's upload polling implementation blindly. Intervals.icu may have different upload response semantics. Implement only the processing/polling behavior documented for Intervals.icu.

### 4.5 Activity URL and external ID

The API cookbook documents `external_id` as an optional identifier supplied by the uploading application. Use it to associate a remote activity with a Kinetiqo local activity and to support troubleshooting. It is not, by itself, a guarantee that every retry is idempotent.

If Intervals.icu provides an activity URL template feature, use the stable external ID to link from Intervals.icu back to Kinetiqo. Keep the template configurable in the provider application settings rather than hard-coding an unverified route.

---

## 5. Integrations screen — tab-driven provider design

### 5.1 Required visual change

The Integrations screen should be **tab-driven**, with one dedicated tab per platform. This replaces a crowded multi-card layout where every provider's credentials and options are visible at once.

Use the same tab interaction and visual language as the existing Setup screen. Inspect and reuse the actual Setup tab component/style, focus behavior, sizing constants, keyboard navigation and Android TV D-pad navigation. Do not introduce a visually unrelated tab widget.

Required provider tabs:

1. **Strava**
2. **Garmin Connect**
3. **Intervals.icu**

Each tab owns its own content, connection state, credentials, disclosure, preferences and status. Switching tabs must not reset unsaved values in another tab or trigger a network operation.

### 5.2 Layout concept

```text
+-----------------------------------------------------------------------+
|  Integrations                                              [ Back ]   |
|                                                                       |
|  [ Strava ]  [ Garmin Connect ]  [ Intervals.icu ]                    |
|  -------------------------------------------------------------------  |
|                                                                       |
|  [ Intervals.icu logo/name ]                [ Connected ]             |
|                                                                       |
|  Account                                                               |
|  Connected as: Athlete display name                                   |
|  [ Connect ]  [ Test connection ]  [ Disconnect ]                     |
|                                                                       |
|  Upload behavior                                                       |
|  [x] Automatically upload completed Kinetiqo activities               |
|                                                                       |
|  Privacy & data                                                        |
|  Kinetiqo sends completed FIT activity files, including recorded      |
|  power/HR/cadence and supported lap/session data, to Intervals.icu.    |
|  [x] I understand and agree                                            |
|                                                                       |
|  Last sync: 2026-12-21 09:00 · 12 uploaded · 1 failed                  |
|  [ Retry failed ]                                      [ Help ]        |
+-----------------------------------------------------------------------+
```

This is a conceptual wireframe, not a pixel-perfect specification. Actual dimensions and styling must follow the repository's current UI skill and Setup screen.

### 5.3 Tab behavior and visual states

- Tabs are horizontally arranged near the top of the Integrations content area.
- Active tab uses the existing Setup selected-tab treatment.
- Inactive tabs remain visible and keyboard/D-pad focusable.
- Each tab shows a small connection-state indicator or concise status text without relying on color alone.
- Tab labels and order remain stable: Strava, Garmin Connect, Intervals.icu.
- Switching tabs preserves current in-memory edits and does not implicitly save credentials or initiate authorization.
- A provider's tab remains accessible when disconnected or unavailable.
- Use the existing fullscreen/ambient page skeleton, safe zones, typography, spacing, icon treatment, click sound and dark theme conventions from `.agents/skills/kinetiqo-ui-sizing/SKILL.md`.
- The tab content must fit desktop and Android TV layouts. On TV, left/right moves between tabs; up/down moves within the active tab; Select activates; Back/Escape exits the screen or closes the current dialog as appropriate.
- Maintain logical focus order and visible focus. Do not steal focus on a background sync status update.
- Keep provider-specific forms vertically scrollable if necessary, with action controls reachable without a mouse.

### 5.4 Intervals.icu tab content

**Header**
- Intervals.icu wordmark/name using permitted brand assets and attribution.
- Connection status: Not connected, Connecting, Connected, Reauthorization required, Error.
- When connected, show the athlete display name if available; otherwise show a generic connected label.

**Account actions**
- Primary action: Connect to Intervals.icu.
- Connected state: Reconnect (only if needed), Test connection, Disconnect.
- Test connection must make a lightweight authenticated request documented for the API and report the account/permission result. It must not upload a dummy activity.
- Do not display a personal API-key text box.

**Upload behavior**
- Toggle: Automatically upload completed activities.
- Explain that this applies only to activities recorded in Kinetiqo after the setting is enabled; it does not backfill the entire local activity history.
- Auto-upload defaults OFF.
- Manual upload remains available per activity regardless of auto-upload preference, provided the account is connected and consent is current.

**Privacy and consent**
- A provider-specific disclosure explains that completed activity FIT files are transferred to Intervals.icu.
- Describe data categories: timestamps, power, heart rate, cadence, speed/distance when present, laps/session metadata and supported HRV/RR data.
- Explain that Intervals.icu processes and stores the uploaded activity under its own service terms and account settings.
- Required checkbox/accept action before first connection or first upload, following the existing provider consent pattern.
- Record consent version and acceptance timestamp separately for this provider.
- If disclosure materially changes, require renewed consent before the next transfer.
- Do not promise private visibility unless a documented API option is implemented and verified. Do not assume the provider's default privacy setting.

**Status**
- Last successful upload time.
- Last error, if any, with concise remediation.
- Number of uploaded/failed/pending activities where available from local sync history.
- Optional **Retry failed** action, scoped only to retryable Intervals.icu failures.

### 5.5 Strava and Garmin tabs

This document does not request redesigning their underlying behavior. Move or host the existing provider content inside the corresponding tabs while preserving:

- Existing credential fields and setup help.
- Existing OAuth/unofficial Garmin authentication flow.
- Existing legal acceptance and privacy controls.
- Existing auto-upload and visibility preferences.
- Existing connect/disconnect/test actions.
- Existing sync state and error messaging.
- Existing keyboard and TV focus behavior.

Do not change Garmin's unofficial status or present it as an official Garmin partner integration. Do not change Strava's requirement for the user's own developer application credentials and `activity:write` permission.

### 5.6 Integration screen state model

The Integrations screen should read provider state from the relevant services/repository rather than own duplicate persisted settings.

Suggested UI states per tab:

| State | Meaning | UI |
|---|---|---|
| Not configured | No valid credentials | Connect/setup prompt |
| Disconnected | User disconnected | Connect action |
| Authorizing | Browser flow in progress | Progress + Cancel |
| Connected | Valid credentials and required scope | Connected identity + controls |
| Refreshing | Token refresh in progress | Non-blocking progress |
| Reauthorization required | Refresh permanently rejected or scope missing | Reconnect action + explanation |
| Upload paused | User disabled auto-upload | Manual upload remains available |
| Error | Provider unavailable/configuration failure | Error + retry/help |

---

## 6. Application architecture

### 6.1 Proposed components

Names are suggestions; adapt to repository naming conventions after inspecting current source files.

- `IntervalsIcuAuth`: OAuth authorization, callback validation, token exchange, refresh and revocation.
- `IntervalsIcuClient`: authenticated REST requests, common headers, response parsing, rate-limit metadata and typed API errors.
- `IntervalsIcuUploader`: FIT multipart upload and provider-specific response interpretation.
- `IntervalsIcuSyncService`: serial upload queue, activity lifecycle integration, retry/reconciliation and persisted state transitions.
- `IntervalsIcuCredentials` or existing credential value type: versioned access/refresh token bundle and expiry.
- `WorkoutRepository`: provider-specific preference, credential and activity-upload persistence methods.
- `MainWindow`: instantiate service, wire UI and activity lifecycle, expose provider state to Integrations and Activities.
- Existing `FitExporter`: unchanged shared FIT payload source.

Keep HTTP/authentication details out of `MainWindow`. Keep provider-specific API details out of `WorkoutRepository`.

### 6.2 Dependency direction

```text
MainWindow
  |-- Integrations tab UI
  |-- Activities list / result actions
  |-- activity-completed event
  |
  +--> IntervalsIcuSyncService
          |-- IntervalsIcuAuth
          |-- IntervalsIcuUploader
          |     +-- IntervalsIcuClient
          |-- WorkoutRepository
          +-- FitExporter (shared payload input)
```

The sync service should depend on interfaces or injectable collaborators where useful for tests. The HTTP client must be replaceable by a local mock server in tests.

### 6.3 Reuse versus isolation

Reuse:
- `FitExporter::encodeActivity()`.
- Existing activity ID and `RecordedActivity` loading path.
- Existing SQLite database connection and migration mechanism.
- Existing encrypted credential envelope utility, while documenting its limitations.
- Existing queue/state UI patterns.
- Existing Setup-style tabs and focus helpers.
- Existing Qt HTTP test fixtures where appropriate.

Keep independent:
- OAuth client and token lifecycle.
- Provider preferences.
- Credential bundle.
- Consent version/timestamp.
- Upload state rows.
- API error classification.
- Retry/backoff policy.
- Provider-specific UI content.

Do not create a generic provider credential table migration that risks changing or re-encrypting Garmin/Strava secrets as part of this feature.

---

## 7. Persistence and database model

Inspect the current SQLite schema and migration conventions before implementation. The following is a logical model, not a demand to use these exact table names if equivalent provider-specific tables already exist.

### 7.1 Provider preferences

Persist at least:

- `auto_upload_enabled` — boolean, default false.
- `consent_version` — string or integer identifying the accepted disclosure.
- `consent_accepted_at_utc` — nullable UTC timestamp.
- `last_success_at_utc` — nullable UTC timestamp.
- `last_error_code` — nullable provider-neutral code.
- `last_error_message` — sanitized user-facing message; no secrets.
- `created_at_utc`, `updated_at_utc`.

Provider identity is fixed to `intervals_icu`; do not overload Garmin or Strava preference keys.

### 7.2 Credentials

Persist a versioned encrypted credential bundle containing only fields required by the actual OAuth response:

- Access token.
- Refresh token, if issued.
- Token type.
- Expiration timestamp.
- Granted scopes.
- Intervals.icu athlete ID, if returned/needed.
- Display name, if returned and useful.
- Credential schema version.

Encrypt using the existing credential storage helper, but do not claim this is OS-backed protection. The repository currently documents that the application-level AES-256-GCM key is embedded in the binary; this protects against casual SQLite inspection, not a determined reverse engineer. The new feature must not worsen this limitation. Track OS-backed secret storage as a separate security improvement.

Do not persist authorization code, OAuth state or PKCE verifier after the flow completes.

### 7.3 Per-activity upload state

Use a dedicated Intervals.icu upload-state table or the repository's established provider upload table pattern. Required logical fields:

- Local `activity_id` foreign key/reference.
- Provider key (`intervals_icu`) if using a shared table.
- State.
- Stable `external_id`.
- Remote Intervals.icu activity ID, nullable until known.
- Upload attempt count.
- Last attempt timestamp.
- Last success timestamp.
- Retry-after timestamp.
- Last HTTP status.
- Sanitized error code/message.
- Optional response/job identifier only if the API actually returns one.
- Created/updated timestamps.

Add a uniqueness constraint on `(provider, activity_id)` or `activity_id` in a provider-specific table. Repeated manual/automatic requests must update the same logical row rather than create duplicates.

Suggested states:

- `not_uploaded`
- `queued`
- `uploading`
- `processing` (only if provider processing is asynchronous)
- `uploaded`
- `failed_retryable`
- `failed_permanent`
- `outcome_unknown`
- `disabled` (presentation state only; avoid erasing prior uploaded history when auto-upload is off)

Do not mark an already uploaded activity as `not_uploaded` merely because auto-upload is disabled.

### 7.4 Migrations

- Add a new additive migration.
- Never drop or rewrite Strava/Garmin tables.
- Initialize auto-upload as false.
- Initialize consent as absent.
- Existing activities should have no Intervals.icu upload row until manually uploaded or queued by a future explicit backfill feature.
- Make migration transactional and safe to run on desktop and Android.
- Add migration tests against both a fresh database and a database created by the previous released schema.
- Preserve backward compatibility with older application versions to the extent supported by the current migration strategy.

---

## 8. Sync workflow, idempotency and recovery

### 8.1 Activity completion

1. Complete workout recording and persist the `RecordedActivity` locally.
2. Update the activity result screen immediately; provider availability must not delay it.
3. If Intervals.icu is connected, consent is current and auto-upload is enabled, enqueue the local activity.
4. The queue loads the persisted activity by local ID and obtains FIT bytes from `FitExporter`.
5. Validate payload and credentials.
6. Upload using the stable external ID.
7. Interpret response and persist each state transition.
8. Update Integrations status, Activities indicator and activity result without blocking the UI thread.

If any prerequisite is missing, do not silently upload. The local activity remains complete and manually exportable.

### 8.2 Manual upload and re-upload

- Provide **Upload to Intervals.icu** for a never-uploaded activity.
- Provide **Retry upload** for retryable failures.
- Provide **Re-upload** only if the API supports replacing an existing activity file or if the user explicitly confirms that a new activity may be created. Do not silently create a second remote activity.
- For an already uploaded activity, the default action should be **Open in Intervals.icu** if a verified remote URL can be constructed from the returned activity ID, otherwise show the remote ID and status.
- If the API supports uploading a replacement file to an existing activity, treat that as a separate explicit operation and verify the current endpoint semantics. Do not assume the ordinary POST upload replaces an existing activity.
- Confirm before retrying an `outcome_unknown` upload if reconciliation cannot determine whether the provider accepted it.

### 8.3 Duplicate prevention

Intervals.icu documentation/cookbook describes duplicate detection for uploaded activity files, including file-content hash checking. Treat that as a provider-side safety net, not the only idempotency mechanism.

Kinetiqo must:
- Keep one stable external ID per local activity.
- Persist the remote ID after successful upload.
- Prevent concurrent duplicate uploads for the same provider/activity pair.
- Serialize uploads through the provider queue.
- Avoid retrying ambiguous uploads immediately.
- Reconcile an unknown result using documented API capabilities before another POST.
- Treat a provider-confirmed duplicate as an idempotent success only if it is demonstrably the same Kinetiqo activity.
- Never delete remote activities automatically to “fix” duplicates.

### 8.4 Retry policy

Retry only transient errors:

- Network unavailable before request transmission.
- Temporary DNS/TLS/connectivity errors.
- HTTP 408, 429 and documented transient 5xx responses.
- Provider-documented temporary processing failure.

Do not automatically retry:
- Invalid FIT payload.
- Missing required scope.
- HTTP 400/403 or other permanent validation/permission failures.
- Invalid/revoked refresh token until user reconnects.
- User cancellation.
- Ambiguous upload outcome until reconciled.

Use bounded exponential backoff with jitter for transient failures. Respect `Retry-After` exactly when present. Persist retry scheduling so app restart does not reset the provider's backoff. Do not spin or poll continuously.

### 8.5 Rate limits

- Read and persist rate-limit headers if Intervals.icu returns them.
- Respect HTTP 429 and `Retry-After`.
- Apply conservative request pacing even when headers are absent.
- Do not poll for status unless the upload API explicitly requires it.
- Do not run periodic “is my activity there?” polling.
- Surface a useful message when a rate limit delays an upload; keep the local activity available.

### 8.6 Cancellation and app shutdown

- Cancellation before request transmission should stop the upload and return to a retryable state.
- Cancellation after transmission may produce an ambiguous outcome; persist `outcome_unknown`.
- Ignore late callbacks after cancellation or after a newer attempt has superseded the old attempt. Use attempt IDs/generation counters like the existing Strava cancellation pattern.
- On startup, recover stale `queued`/ `uploading`/ `processing` rows. Do not leave them permanently stuck.
- For stale in-flight uploads, mark unknown or retryable according to whether request transmission could have occurred; do not blindly upload again.
- App shutdown must not corrupt local activity or provider state.

---

## 9. Privacy, legal and data handling

### 9.1 User disclosure

Before the first upload, explain that Kinetiqo sends a completed FIT activity file to Intervals.icu. The file may contain:

- Activity start time and elapsed timestamps.
- Power, heart rate and cadence samples.
- Speed and distance where recorded/estimated by Kinetiqo.
- Lap and session information.
- Device/producer metadata contained in the FIT file.
- RR interval/HRV information when the sensor and exporter provide it.

The exact contents depend on available sensors and the shared FIT exporter. Do not imply that Kinetiqo sends only aggregate statistics.

### 9.2 Data minimization

- Send only the FIT activity and optional activity name/description/external ID needed for the integration.
- Do not send athlete email, local file paths, device serial numbers or unrelated profile fields unless required by the API and explicitly disclosed.
- Do not upload existing historical activities automatically as part of connecting.
- Do not upload wellness metrics in Phase 1.
- Do not access or mirror activities imported into Intervals.icu from Garmin or Strava.

### 9.3 Consent and terms

- Maintain provider-specific consent separate from Strava and Garmin consent.
- Store accepted disclosure version and UTC timestamp.
- Provide links to Intervals.icu terms/privacy information and Kinetiqo's own privacy notice.
- Re-prompt when the disclosure materially changes.
- If the user withdraws consent, disable automatic upload immediately. Existing remote copies remain on Intervals.icu unless the user deletes them there.

### 9.4 Intervals.icu third-party data restrictions

Intervals.icu's API terms and developer guidance can restrict access to data originating from third-party services. The provider has also published notices concerning Strava and Garmin data availability through its API. Therefore:

- Phase 1 must upload only Kinetiqo-originated FIT files.
- Do not use Intervals.icu API as a way to read Strava-originated activities or Garmin-originated data.
- Do not assume that a connected Intervals.icu account grants Kinetiqo rights to redistribute all data visible in the user's Intervals.icu UI.
- Do not build an AI Coach data ingestion feature from Intervals.icu until current terms, source restrictions, scopes and user authorization have been reviewed.
- Re-check the current API terms and provider announcements before every future expansion.

### 9.5 Credential security

- Never log credentials.
- Use TLS for every API request.
- Validate OAuth state and registered redirect URI.
- Use PKCE where supported/required for the selected client type.
- Keep tokens in the existing encrypted credential store and clear them on disconnect.
- Avoid clipboard exposure and credential display in UI.
- Document the embedded-key limitation honestly; a future OS-backed secret store should be planned for Windows Credential Manager/DPAPI, Linux Secret Service/libsecret and Android Keystore where supported.
- Do not ship a confidential OAuth client secret in public source or a public binary.

---

## 10. Error model and user-facing messages

Map HTTP/API failures to stable internal error codes. Keep raw provider response bodies out of ordinary UI and logs; parse only safe fields and redact all tokens/credentials.

| Condition | Internal classification | User-facing behavior |
|---|---|---|
| No connection | `not_connected` | “Connect your Intervals.icu account to upload.” |
| Consent missing/outdated | `consent_required` | Show disclosure; no request sent |
| Authorization cancelled | `authorization_cancelled` | “Connection was cancelled.” |
| Invalid state/callback | `oauth_callback_invalid` | “Authorization could not be verified. Please try again.” |
| Missing activity write scope | `scope_missing` | “Intervals.icu did not grant activity upload permission. Reconnect and approve it.” |
| Expired token, refresh succeeds | `token_refreshed` | Continue operation without a blocking error |
| Refresh rejected | `reauthorization_required` | “Reconnect your Intervals.icu account.” |
| HTTP 400 / invalid FIT | `invalid_activity` | “Intervals.icu rejected this activity file.” |
| HTTP 401 after refresh | `authentication_failed` | Reconnect required |
| HTTP 403 | `permission_denied` | Explain permission/account restriction; do not call it token expiry |
| HTTP 404 | `resource_not_found` | Contextual error; do not invent a missing resource |
| HTTP 409 / duplicate | `duplicate` | Reconcile; mark success only when same activity is confirmed |
| HTTP 429 | `rate_limited` | Show deferred retry time |
| HTTP 5xx | `provider_unavailable` | Retry later with backoff |
| Network timeout after send | `outcome_unknown` | “Upload result is unknown. Check Intervals.icu before retrying.” |
| Local FIT encoding failure | `fit_export_failed` | “Could not prepare the activity for upload.” |
| SQLite persistence failure | `local_storage_error` | Do not claim upload state was saved; retain enough in-memory context for safe recovery |

All user-facing messages should be concise and actionable. Detailed diagnostic logs may include request correlation IDs, endpoint path, elapsed time, HTTP status and sanitized provider error codes, but never credentials or raw sensitive payloads.

---

## 11. Activities list and activity result UI

Extend existing provider status presentation without changing the meaning of current Garmin/Strava indicators.

- Add an Intervals.icu provider indicator for every activity.
- Use the same visual size, icon conventions, spacing and tooltip behavior as Garmin and Strava.
- Distinguish not uploaded, queued, uploading, processing (if applicable), uploaded, failed and unknown.
- Do not show “disabled” as if an activity failed; auto-upload disabled is a provider preference, not an activity error.
- Add an Intervals.icu action to the existing provider upload/re-upload menu.
- For uploaded activities, offer **Open in Intervals.icu** only when a valid remote activity URL is available from a documented response or verified URL format.
- For failures, show a sanitized reason and retry action.
- Do not let a failure in one provider alter another provider's indicator or activity state.
- The Activity Result screen must render immediately; provider uploads are background tasks.

---

## 12. Testing strategy

All tests must use an injectable HTTP transport/local mock HTTP server. No test should require a real Intervals.icu account, network access or production client secret.

### 12.1 OAuth tests

- Generates unique cryptographically secure state.
- Valid callback state succeeds.
- Missing, mismatched and replayed state fail.
- Provider denial/cancel is handled.
- Missing authorization code fails.
- Callback timeout and port collision are handled.
- Exact redirect URI is used in authorization and token exchange.
- PKCE is included only for the registered client type and according to current provider docs.
- Token response parsing and expiry calculation are correct.
- Required scope is checked.
- Refresh-token rotation is persisted atomically.
- Concurrent refresh requests share one refresh operation.
- Invalid refresh token transitions to reauthorization-required.
- Disconnect clears local tokens even when remote revocation fails.
- Logs redact token-shaped strings and Authorization headers.

### 12.2 Upload tests

- Correct multipart field name and FIT content type.
- Correct endpoint path and athlete ID `0`.
- Bearer token is attached.
- Activity name, description and stable external ID are encoded correctly.
- FIT bytes exactly match `FitExporter::encodeActivity()`.
- Empty/invalid FIT is rejected before HTTP request.
- Successful response persists remote ID and uploaded state.
- Async processing is handled only if the current API contract requires it.
- Duplicate response behavior is classified correctly.
- 400, 401, 403, 404, 409, 429 and 5xx are classified.
- `Retry-After` is honored.
- Token refresh and one retry on 401 works.
- No blind second upload occurs after ambiguous timeout.
- Cancellation invalidates stale callbacks.
- SQLite write failure does not report a persisted success.
- App restart recovers stale in-flight states safely.

### 12.3 Integration and UI tests

- New database migration on a fresh DB.
- Upgrade from the current released schema.
- Intervals.icu preferences and credentials are independent from Garmin/Strava.
- Disconnecting Intervals.icu leaves Garmin/Strava connected.
- Enabling Intervals.icu auto-upload does not enable other providers.
- Disabling it does not delete prior remote upload history.
- Activity completion queues Intervals.icu only when connected, consented and enabled.
- Manual upload works with auto-upload disabled.
- Activity row indicator and result screen update.
- Tab switching preserves state and does not trigger uploads.
- D-pad/keyboard navigation works across tabs and tab content.
- UI remains usable at supported desktop resolutions and Android TV focus sizes.
- Provider error does not block workout completion or the other provider queues.

### 12.4 Live acceptance checklist

A live test must be run by an authorized developer/account owner after OAuth app approval:

1. Connect a dedicated test Intervals.icu account.
2. Verify the requested scope shown to the user.
3. Upload a short indoor cycling test activity.
4. Verify the activity appears once in the expected athlete calendar.
5. Inspect power, heart rate, cadence, timestamps, laps and duration.
6. Confirm the displayed name and description.
7. Confirm external ID mapping and activity URL behavior if configured.
8. Test auto-upload with a second activity.
9. Test manual upload with auto-upload disabled.
10. Test token refresh/restart if practical.
11. Test a forced network failure and safe retry.
12. Disconnect and verify future automatic uploads stop.
13. Verify previously uploaded activities remain in Intervals.icu.
14. Confirm Garmin and Strava integrations continue to work independently.

Do not claim production readiness based only on mock tests or successful compilation.

---

## 13. Implementation phases and acceptance criteria

### Phase 0 — API and application registration

- Read current API reference and terms.
- Register Kinetiqo OAuth application and confirm native desktop client requirements.
- Confirm redirect URI, PKCE support, client secret handling, scopes, token refresh and revocation behavior.
- Confirm upload endpoint request/response schema and duplicate semantics.
- Record verified details in tests and implementation comments.

**Exit criteria:** No guessed OAuth or upload contract remains.

### Phase 1 — Provider foundation

- Add Intervals.icu preferences and encrypted credential persistence.
- Implement OAuth flow and authenticated API client.
- Implement token refresh, scope validation, disconnect and test connection.
- Add mock tests.

**Exit criteria:** User can connect/disconnect a test account; no upload yet; existing providers unaffected.

### Phase 2 — Upload lifecycle

- Implement FIT multipart uploader using shared FitExporter.
- Implement sync service and serial queue.
- Add stable external ID, remote ID mapping, persisted status and safe retry/reconciliation.
- Wire activity completion and manual upload.
- Add automated tests.

**Exit criteria:** A mock end-to-end upload succeeds; ambiguous failures do not cause blind duplicates.

### Phase 3 — Integrations tab UI

- Convert Integrations screen to Setup-style provider tabs: Strava, Garmin Connect, Intervals.icu.
- Move existing Strava and Garmin content without behavior regression.
- Add Intervals.icu tab, consent, auto-upload and connection status.
- Verify desktop, keyboard and Android TV D-pad navigation.

**Exit criteria:** All three providers are separately configurable and independently operable.

### Phase 4 — Activity surfaces and live acceptance

- Add Intervals.icu indicator and actions to Activities and Activity Result.
- Complete live upload acceptance with authorized account.
- Update user documentation and README feature list only after implementation is actually shipped.
- Record remaining platform limitations.

**Exit criteria:** Live test confirms one successful upload, auto-upload, manual upload, safe retry and disconnect behavior.

### Out of scope for this concept's first implementation

- Importing Intervals.icu activity history into Kinetiqo.
- Reading Strava-originated activities or Garmin-originated data from Intervals.icu.
- Wellness upload/read (weight, resting HR, HRV, steps).
- Planned workout/calendar synchronization.
- Workout library synchronization.
- AI Coach querying Intervals.icu directly.
- Automatic backfill of old Kinetiqo activities.
- Automatic remote activity deletion or editing.
- Cloud account synchronization of Kinetiqo's local activity database.

These can be specified later as separate features with their own scopes, consent, data-source restrictions and acceptance criteria.

---

## 14. Definition of done

The integration is complete only when all of the following are true:

- [ ] Kinetiqo OAuth application is registered and approved as required.
- [ ] OAuth flow follows the current Intervals.icu native-client requirements.
- [ ] Only minimum activity upload scope is requested.
- [ ] Credentials are stored encrypted and never logged.
- [ ] Intervals.icu preferences, consent and upload states are provider-specific.
- [ ] Existing Strava and Garmin behavior is preserved.
- [ ] Integrations UI uses three Setup-style tabs.
- [ ] Intervals.icu auto-upload defaults OFF.
- [ ] Manual upload works independently of auto-upload.
- [ ] Upload uses shared FIT exporter and preserves available telemetry.
- [ ] Stable external ID and remote activity ID are persisted.
- [ ] Duplicate and ambiguous outcomes are handled safely.
- [ ] Rate limits and Retry-After are respected.
- [ ] Activity status is visible in Activities and Activity Result.
- [ ] Disconnect clears local authorization and stops future uploads without deleting remote activities.
- [ ] Unit, mock HTTP, migration and UI navigation tests pass.
- [ ] Live acceptance test is completed and documented.
- [ ] User documentation accurately describes the provider and limitations.

---

## 15. References

- [Intervals.icu Open API](https://www.intervals.icu/features/open-api/)
- [Intervals.icu API reference](https://intervals.icu/api-docs.html)
- [Intervals.icu OAuth support](https://forum.intervals.icu/t/intervals-icu-oauth-support/2759)
- [Intervals.icu API Integration Cookbook](https://forum.intervals.icu/t/intervals-icu-api-integration-cookbook/80090)
- [Intervals.icu API Terms and Developer Guidelines](https://www.intervals.icu/api-terms/)
- [Kinetiqo Trainer Garmin integration concept](garmin-upload.md)
- [Kinetiqo Trainer Strava API implementation guide](../docs/STRAVA_API.md)
- [Kinetiqo Trainer user guide](../docs/USAGE.md)
- [Kinetiqo Trainer repository](https://github.com/lhotakj/kinetiqo-trainer)

---

## 14. Implementation progress

### Phase 1 — upload transport foundation (in progress)

The first implementation slice adds:

- A dedicated `IntervalsIcuUploader` using Qt 6 networking and multipart FIT upload.
- The documented authenticated-athlete endpoint: `POST /api/v1/athlete/0/activities`.
- Stable `kinetiqo:<local-activity-id>` external IDs.
- Optional activity name and description query parameters.
- Basic FIT header/length validation before transmission.
- HTTP/network error reporting, including actionable handling for authorization expiry and rate limiting.
- Response parsing that does not fabricate a remote activity ID when the provider has only acknowledged receipt.

The uploader is wired into the main application CMake target. A focused test target covers URL construction and success/error response parsing.

### Verified API behavior and implementation caveats

- The OAuth public-client documentation does not establish a refresh-token lifecycle for this integration. Do not copy Strava's refresh-token rotation logic. Persist only fields actually returned by the OAuth token response and require reauthorization after an authorization failure unless the live provider contract documents a refresh mechanism.
- An HTTP 2xx upload response without a confirmed activity ID is an accepted/pending result, not proof that the activity is fully processed. The sync service must preserve that distinction.
- This transport layer is not yet exposed to users. OAuth, encrypted credential persistence, preferences/consent, serialized upload orchestration, activity status/retry UI and end-to-end reconciliation remain pending.
