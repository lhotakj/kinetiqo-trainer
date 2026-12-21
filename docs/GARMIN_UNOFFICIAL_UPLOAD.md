# Garmin Connect integration (unofficial)

## Current implementation

Kinetiqo Trainer currently contains a user-facing Garmin integration, not just
standalone transport primitives. The integration is wired through
`MainWindow`, `GarminSyncService`, `GarminConnectAuth`,
`GarminConnectUploader`, `WorkoutRepository` and the shared FIT exporter.

| Capability | Current implementation |
|---|---|
| Entry point | Integrations page in the desktop application |
| Authentication | Garmin SSO session, CSRF handling, OAuth1-to-OAuth2 exchange, session verification, proactive renewal and one-time HTTP 401 recovery through a centralized asynchronous client |
| MFA | In-app continuation using the active authentication session and cookies |
| Password handling | Password is used in memory for sign-in and is not persisted |
| Credentials | Versioned AES-256-GCM encrypted credential bundle in a dedicated SQLite table; legacy encrypted settings are migrated only after read-back verification |
| Activity payload | FIT generated from the locally recorded activity |
| Upload | Multipart FIT upload to Garmin Connect's private import endpoint |
| Workflow | Manual upload/re-upload and optional auto-upload after activity recording |
| State | Per-activity status, remote ID, privacy, attempts, timestamps and last error |
| UI | Garmin-specific activity indicator, busy/error/success states and retry action |
| Privacy | Requests Private visibility when selected; best-effort endpoint behavior |
| Tests | Local mock/fixture tests for FIT validation, AES-GCM, encrypted SQLite, legacy migration, refresh/retry concurrency and upload ambiguity; no live account proof |

The implementation status above describes source-code capability. It does not
mean that Garmin has approved the integration or that every Garmin account,
region, MFA challenge or upload will work against the live service.

## Critical status and support boundary

This integration is **unofficial and reverse-engineered**. It uses private
Garmin Connect SSO/OAuth exchange behavior and the private import-style
endpoint. It is not the Garmin Developer Program Partner Activity Upload API,
is not Garmin-approved, and may stop working when Garmin changes its services,
anti-automation controls or terms.

The current upload endpoint is:

`POST https://connectapi.garmin.com/upload-service/upload/.fit`

It uses a Garmin Connect OAuth2 bearer token and Garmin-client-style request
headers. Treat all endpoint details as implementation internals, not a stable
public contract. Do not promise compatibility or imply Garmin endorsement.

## Authentication and MFA

The Qt authentication client performs the following sequence:

1. Retrieves the public Garmin OAuth consumer document.
2. Fetches the Garmin SSO sign-in page and CSRF token.
3. Submits the user's credentials through an in-memory Qt network session.
4. Emits an MFA-required state when Garmin challenges the login; the user
   supplies the code in the Integrations UI.
5. Completes the SSO service-ticket exchange and OAuth1-to-OAuth2 exchange.
6. Verifies the resulting session against the Garmin profile endpoint.
7. Stores the complete credential bundle in SQLite only after validation and
   successful encryption/transaction commit.

`GarminConnectClient` is the authority for authenticated Garmin API requests.
It refreshes OAuth2 tokens when expiration is within 60 seconds, serializes
concurrent refreshes, and retries an explicit HTTP 401 once. A temporary
network or server failure preserves the previous credential bundle and does
not by itself request MFA. Confirmed rejection of the OAuth1 token/secret
requires the user to reconnect.

The same live authentication object retains the session cookies during MFA.
An interrupted MFA challenge cannot be resumed after application restart.
Passwords and MFA codes must never be logged, written to disk, or requested
through chat/support channels.

## FIT activity upload lifecycle

A completed ride is first persisted locally. Garmin upload is independent of
that local save and is queued only when auto-upload is enabled or the user
explicitly selects upload/re-upload.

The uploader validates the FIT envelope (header, declared data length and
CRCs). Both legacy 12-byte FIT headers (no header CRC) and 14-byte headers
(with header CRC) are accepted; the trailing file CRC is always checked. It
submits the file as multipart data, classifies provider errors and extracts the
remote import/activity identifier where available. When Private visibility
is selected, it attempts the corresponding metadata update. A successful
transport response is not proof of durable Garmin-side processing; the
integration must continue to represent provider errors and incomplete results
rather than marking an unconfirmed upload as successful.

When Garmin's upload response omits the activity ID, the uploader matches the
recent activity by its GMT start time. It accepts Garmin's space-separated
timestamp and ISO 8601 timestamps with or without milliseconds, and only
accepts a match within 120 seconds of the local activity start. If an upload
connection fails without an HTTP response, the uploader queries recent
activities before reporting the result. It never automatically repeats an
ambiguous upload.

The Activities list has a dedicated Garmin indicator. The indicator distinguishes
disabled, not uploaded, uploading, uploaded and failed/retry states. The upload
state is stored per local activity and is independent of the current connection
state. On startup, persisted `uploading` or `pending` rows are converted to
failed/retryable states rather than being left stuck; the user is told to check
Garmin Connect for a possible duplicate before manually retrying. Disconnecting
Garmin cancels in-flight local requests and removes locally stored credentials;
it does not delete remote activities.

## Configuration and consent

The Integrations page exposes Garmin account setup, MFA continuation, connection
state, auto-upload and Private preference. Before upload is enabled, the user
must accept the data-transfer disclosure. The application sends recorded FIT
telemetry and activity metadata to Garmin over HTTPS only for an explicitly
requested or enabled upload.

The UI must retain the non-affiliation notice and make clear that Garmin's own
privacy policy and terms govern data after it reaches Garmin Connect. Private
visibility is best-effort; do not describe it as a guaranteed privacy boundary.

## Credential storage and security limitations

The Garmin credential store serializes the complete OAuth1/OAuth2 bundle,
derives a 256-bit key using HKDF-SHA256 with a random per-installation salt,
and encrypts it with AES-256-GCM using a fresh 96-bit nonce and 128-bit tag.
The authenticated, versioned ciphertext and salt are persisted transactionally
in the dedicated `garmin_credentials` SQLite table. Legacy Garmin secrets in
the encrypted settings entry are retained unless the new record can be read
back and verified. Windows uses BCrypt CNG; Linux and Android use OpenSSL EVP.
The v6.1 builder definition compiles pinned OpenSSL 3.5.10 `libcrypto` for
each Android ABI, and Android CMake selects the matching archive. The builder
image remains local and unpublished. All four Android phone and TV APK ABIs
and both multi-ABI AABs compiled, were signed and passed local package checks;
CI still needs a successful run with the published image.

**Important:** the current application-specific key is embedded in the
application binary. This deters casual inspection of the SQLite database, but
it is not equivalent to DPAPI, Keychain, libsecret or Android Keystore and does
not protect against an attacker who can inspect the executable/APK or run code
as the same user. Keep backups and application data directories private.

## Validation and release checklist

- Automated tests use local mocks/fixtures and validate important protocol,
  persistence, error-classification and FIT framing behavior.
- The Windows build and full CTest suite and the Linux x64 build and CTest suite
  were validated locally. Android phone/TV APKs for all four ABIs and both
  multi-ABI AABs passed local package checks. Linux ARM64 and CI runs with the
  updated builder remain pending.
- No physical Garmin account is available to CI; a green test suite does not
  prove live SSO, MFA, upload acceptance or Garmin-side import completion.
- A live acceptance test must be performed by the account owner with their
  own credentials. Never ask the user to disclose their password, MFA code,
  bearer token or refresh token.
- Recheck this document whenever Garmin auth, upload, privacy or status
  handling changes. The documentation gate and
  `.agents/skills/documentation-maintenance/SKILL.md` define that process.

## Official API alternative

If Kinetiqo Trainer obtains access to Garmin's official Partner Activity Upload
API, implement it as a separate supported transport with Garmin-approved
authorization and scopes. Do not silently relabel or merge the current private
endpoint implementation with an official integration.


### Activity matching timestamps

Garmin Connect `startTimeGMT` values without an explicit UTC offset are treated as UTC clock values, not local times. Explicit ISO offsets remain honored, so duplicate matching is independent of the computer's local time zone. When more than one recent activity has the same closest start time, the fallback refuses to guess an activity ID; the user must verify the result in Garmin Connect rather than risk changing the privacy of an unrelated recording.


### HTTP integration testing

The uploader accepts an injectable API root for tests. The Garmin integration test runs a local HTTP server, verifies the multipart POST path, bearer header and exact FIT payload, and exercises the successful import response without contacting Garmin Connect. This mock does not replace live account acceptance or physical trainer validation.
