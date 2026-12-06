# Garmin Connect unofficial import transport

Kinetiqo Trainer uses Garmin Connect's undocumented import-style activity endpoint, based on the community implementation documented by python-garminconnect.

- `POST https://connectapi.garmin.com/upload-service/upload/fit`
- Multipart field: `file`, filename `kinetiqo-<local activity id>.fit`
- `Content-Type`: `application/octet-stream`
- Import headers: `NK: NT`, `Origin: https://sso.garmin.com`, `User-Agent: GCM-iOS-5.7.2.1`
- Authorization: Garmin Connect OAuth2 bearer token.

This is an undocumented private API, not a Garmin-supported public integration. Garmin may change or block it without notice. The current uploader deliberately does not implement login/session acquisition or persist credentials; callers must supply a valid OAuth2 access token obtained through a separate Garmin Connect authentication component.

HTTP 409 and duplicate messages are surfaced distinctly. HTTP 412 is surfaced as an upload-consent requirement (reported by community clients for EU accounts). The `makePrivate` argument is currently reserved: the import endpoint's success response does not itself prove that the resulting activity is private. Until a tested visibility-update operation is added, users must verify visibility in Garmin Connect.

The uploader is asynchronous and emits `uploadFinished`. Network requests are not made during tests unless a caller explicitly invokes `uploadFit`.