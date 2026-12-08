# Strava API v3 integration

## Current implementation

Kinetiqo Trainer includes an end-to-end Strava integration in the desktop
application. It is implemented through `StravaConnectAuth`,
`StravaConnectUploader`, `StravaSyncService`, `WorkoutRepository` and the
Integrations/Activities UI in `MainWindow`.

| Capability | Current behavior |
|---|---|
| API | Official Strava API v3 |
| Authorization | OAuth2 authorization-code flow with a local loopback callback and state verification |
| Scope | Requires `activity:write`; the granted scope is checked |
| Tokens | Access-token expiry handling and refresh-token rotation |
| Athlete identity | Profile lookup verifies the authorized account |
| Persistence | Encrypted provider-specific credential bundle in local SQLite |
| Upload | FIT multipart upload to Strava's upload endpoint |
| Processing | Polls asynchronous upload status until completion/failure or timeout |
| Duplicate handling | Duplicate response is treated as an idempotent outcome |
| Privacy | Requests `only_me` when Private is enabled and verifies activity visibility |
| Rate limits | Reads rate-limit headers and surfaces usage warnings / Retry-After guidance |
| Workflow | Manual upload/re-upload and optional auto-upload after a recorded activity |
| UI/state | Separate Strava indicator and persisted per-activity status, retry/error state |

## User configuration

Open **Integrations** and configure the Strava application credentials. The
application requires the Client ID and Client Secret for the user's own Strava
developer application. Start browser authorization and grant the requested
activity upload permission. The application validates that the resulting token
includes `activity:write`.

Do not commit a Client Secret or send it through chat. The application does not
ship a shared Kinetiqo production client secret.

## Authorization lifecycle

The authorization client:

1. Creates a random OAuth state value and a loopback redirect listener.
2. Opens the Strava authorization page in the system browser.
3. Validates the callback state and extracts the authorization code.
4. Exchanges the code for access and refresh tokens.
5. Fetches the athlete profile and validates the granted upload scope.
6. Refreshes expired access tokens with the refresh token and persists the
   rotated refresh token before proceeding.

A cancelled or invalid callback is surfaced as an authorization failure. An
incomplete TCP callback is timed out after ten seconds and fails the current
attempt immediately, allowing the user to retry without waiting for the overall
browser-flow timeout. Disconnect clears locally stored Strava credentials and
resets the in-memory session. It does not delete activities already uploaded to
Strava.

## FIT upload lifecycle

The local activity is saved before any provider upload. The sync service queues
the activity when auto-upload is enabled or when the user explicitly selects
upload/re-upload. The uploader validates the FIT payload, sends multipart
content, polls the returned upload ID for processing completion, and then
verifies the resulting activity's privacy when requested.

HTTP 401 from upload, processing polling or visibility verification is treated
as an expired/invalid access-token case and can trigger a single refresh/retry
at the sync-service boundary. HTTP 403 is a permission or scope problem and
must not be misreported as token expiry. Upload, poll and visibility responses
all feed Strava's rate-limit headers into the UI warning path; HTTP 429 reports
Retry-After guidance. Duplicate uploads are handled as idempotent outcomes.
Upload cancellation invalidates outstanding callbacks so a stale request cannot
later overwrite a newer state. On startup, stale `uploading` or `pending` rows
are marked failed/retryable instead of remaining stuck; the user should check
Strava for a possible duplicate before manually retrying.

## Local persistence and security

Strava preferences, legal-acceptance timestamp, encrypted credentials and
per-activity upload state are stored separately from Garmin's corresponding
settings. The current credential envelope uses application-level AES-256-GCM;
its key is embedded in the desktop application binary. This protects against
casual SQLite inspection but is not equivalent to OS-backed secret storage.
See [Garmin integration security notes](GARMIN_UNOFFICIAL_UPLOAD.md#credential-storage-and-security-limitations)
for the shared secret-store limitation.

## Validation boundary

Automated tests use local mock HTTP servers and cover authorization/scope
handling, refresh-token persistence, multipart upload, asynchronous processing,
duplicate responses, privacy verification, 401/403/429 classification,
cancellation and injected SQLite write failures.

CI cannot prove live Strava authorization or provider-side processing. A live
acceptance test must use the user's own Strava application and account. Never
request a Client Secret, refresh token or access token through chat.
