# Garmin Connect unofficial activity upload

Kinetiqo Trainer currently contains an unofficial Garmin Connect authentication and FIT import transport, ported from the working implementation in the `lhotakj/kinetiqo` Python project.

## Authentication flow

The Qt authentication client implements the same sequence as Kinetiqo's `GarminUnofficialClient`:

1. Resolve Garmin OAuth consumer credentials from `GARMIN_OAUTH_CONSUMER_KEY` / `GARMIN_OAUTH_CONSUMER_SECRET`, or fetch the public `oauth_consumer.json` document.
2. Fetch the Garmin SSO sign-in page and its CSRF token.
3. Submit the email/password using an in-memory `QNetworkAccessManager` session.
4. If Garmin requests MFA, emit `mfaRequired()`; the caller supplies the code using `submitMfa()`. The same network manager retains the SSO cookies across this step.
5. Extract the SSO service ticket, exchange it at `/oauth-service/oauth/preauthorized` for OAuth1 credentials, and exchange those credentials at `/oauth-service/oauth/exchange/user/2.0` for an OAuth2 bearer token.
6. Verify the resulting session using `/userprofile-service/socialProfile`.
7. Refresh expired OAuth2 credentials using the stored OAuth1 token.

The authentication class emits `tokensUpdated` so the application can hand token data to a secure credential store. The class itself does not write tokens or passwords to SQLite, QSettings, or logs. Tokens are currently only held in memory unless a caller explicitly persists them.

## FIT upload

The uploader uses Garmin Connect's undocumented import-style endpoint:

- `POST https://connectapi.garmin.com/upload-service/upload/fit`
- Multipart field: `file`, filename `kinetiqo-<local activity id>.fit`
- `Content-Type`: `application/octet-stream`
- Import headers: `NK: NT`, `Origin: https://sso.garmin.com`, `User-Agent: GCM-iOS-5.7.2.1`
- Authorization: Garmin Connect OAuth2 bearer token.

Before sending, it validates the FIT header, declared data length, header CRC and file CRC. HTTP 409 and duplicate messages are surfaced distinctly; HTTP 412 is surfaced as an upload-consent requirement. When requested, the uploader attempts a follow-up activity metadata update to set visibility to Private and reports if that update cannot be confirmed.

## Current limitations

- Garmin endpoints and SSO are private APIs, not a Garmin-supported public integration. Garmin can change or block them without notice.
- Authentication and upload transport are not yet wired into the main application UI or automatic activity workflow.
- MFA continuation currently depends on the same in-process authentication object/session; the MFA challenge is not resumable after restarting the application.
- Secure OS credential storage and token persistence are not yet implemented.
- CI compilation does not prove that Garmin will accept a real account login or activity upload. A live test requires an authorized Garmin account and must be performed by the user.

No Garmin password or token should be pasted into source code, issue trackers, or chat messages.
