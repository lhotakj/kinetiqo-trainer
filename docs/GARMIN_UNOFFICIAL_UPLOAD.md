# Garmin Connect unofficial activity upload

Kinetiqo Trainer contains an unofficial Garmin Connect authentication client, encrypted token persistence primitives, FIT encoding, and an import transport. The implementation is based on the working Python client in `lhotakj/kinetiqo` branch `mcp`.

This is a private, reverse-engineered integration. It is not Garmin's supported Partner API, and Garmin may change or block the endpoints without notice.

## Authentication

The Qt client follows the Python reference:

1. Obtain the public Garmin OAuth consumer document from `https://thegarth.s3.amazonaws.com/oauth_consumer.json` (no credential environment variables).
2. Fetch the Garmin SSO sign-in page and CSRF token.
3. Submit the user's email and password through an in-memory `QNetworkAccessManager` session.
4. If challenged, emit `mfaRequired()`; the caller supplies the code to `submitMfa()`. The same in-process network session retains SSO cookies.
5. Extract the SSO service ticket, exchange it for OAuth1 credentials, then exchange those for OAuth2 tokens.
6. Verify the session against Garmin's social profile endpoint.
7. Refresh OAuth2 credentials using the OAuth1 token when requested by the caller.

The application must never log passwords, OAuth tokens, MFA codes, or authorization headers. Passwords are not persisted.

## Token persistence and security

The repository exposes `saveGarminSecrets()`, `loadGarminSecrets()`, and `clearGarminSecrets()`. The secret-store implementation encrypts serialized token data with AES-256-GCM and stores the authenticated envelope in the SQLite settings table. Windows uses BCrypt CNG; other supported platforms use OpenSSL EVP.

The current key is embedded in the application binary. This protects against casual inspection of the SQLite database, but it is not strong protection against an attacker who can inspect the executable or run code as the same user. Do not describe this as equivalent to DPAPI, Keychain, or libsecret. A future release should move to OS-backed secret storage if the deployment requirements change.

MFA continuation is tied to the live authentication object and its cookies. An interrupted MFA challenge cannot be resumed after application restart.

## FIT upload

The uploader uses Garmin Connect's undocumented import-style endpoint:

- `POST https://connectapi.garmin.com/upload-service/upload/.fit`
- Multipart field: `file`, filename `kinetiqo-<local activity id>.fit`
- Authorization: Garmin Connect OAuth2 bearer token
- Import headers include `NK: NT`, the Garmin SSO origin, and the mobile-client user agent used by the Python reference.

The FIT preflight checks the header signature, declared data length, header CRC, and file CRC. The response handler distinguishes duplicate uploads, authentication/consent failures, throttling, server errors, and successful import identifiers. When requested, the client attempts a follow-up metadata update to set activity visibility to Private.

A successful HTTP upload response is not by itself proof that Garmin has completed asynchronous activity import. Import completion/polling must be handled before the UI can safely present a final imported state.

## Persistence and application integration

The SQLite repository includes Garmin preferences, encrypted secret storage, and per-activity upload state (status, remote ID, privacy, attempts, last error, and timestamps).

These building blocks are not equivalent to a complete end-user workflow. The remaining integration work is to connect login/MFA and token refresh to the UI and repository, expose manual/retry upload actions, trigger optional automatic upload after recording, and reconcile asynchronous import results with persisted upload state.

## Validation boundary

Automated compilation and unit tests do not prove Garmin account authentication or acceptance of an uploaded activity. A live acceptance test requires an authorized Garmin account, may require interactive MFA, and must be performed by the account owner. Never request that the user send their password or MFA code through chat.

Until that test is completed, describe the feature as an unverified unofficial integration rather than claiming live Garmin upload works.
