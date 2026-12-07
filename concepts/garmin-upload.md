# Kinetiqo Trainer — Garmin Connect Upload & Integration Concept

> **Document type:** Concept & architecture proposal  
> **Status:** Implemented end-to-end in the current desktop branch for UI, authentication, manual/automatic upload and persisted per-activity status; live Garmin service acceptance remains unverified.  
> **Primary objective:** Enable Kinetiqo Trainer to authenticate with Garmin Connect, upload recorded indoor cycling `.FIT` activities automatically or manually (with optional **Private** visibility), track per-activity upload outcomes, support re-upload from activity views, and comply with Garmin API, brand, and legal requirements.

---

> **Implementation note (2026-12-06):** This document distinguishes the original target design from the implementation actually present on `feature/garmin-connect-upload`. The current implementation is an **unofficial Garmin Connect web/mobile-session integration**, not the official Garmin Developer Program OAuth/partner API described in parts of the original proposal. Do not describe it as Garmin-approved or production-validated.

## Current implementation update — 2026-12-07

> This section supersedes stale statements in the original proposal below.
> The original sections remain useful as design history, but references to
> missing Integrations UI, missing manual/automatic upload wiring, or
> repository-only upload primitives no longer describe the current branch.

| Capability | Current state | Implementation |
|---|---|---|
| FIT activity export | Implemented | `FitExporter::encodeActivity()` and `writeFile()`; file/device, record, lap, session and activity messages with CRCs |
| Recorded activity lifecycle | Implemented | Workout telemetry is persisted as `RecordedActivity`; activity list, result view and FIT export are wired in `MainWindow` |
| Garmin sign-in | Implemented in UI | SSO/CSRF, OAuth1-to-OAuth2, session verification, token refresh and MFA continuation |
| Garmin credential persistence | Implemented | AES-256-GCM encrypted envelope in local SQLite; embedded-key limitation applies |
| Garmin upload | Implemented in UI | Manual upload/re-upload and optional auto-upload after recording through `GarminSyncService` |
| Garmin status | Implemented | Independent per-activity state and provider indicator in Activities list |
| Strava sign-in/upload | Implemented in UI | Official API v3 OAuth2, browser loopback callback, refresh-token rotation, FIT multipart upload and asynchronous processing |
| Strava status | Implemented | Independent preferences, credentials, per-activity state, retry and activity indicator |
| Consent and privacy | Implemented | Provider-specific legal acceptance gate; Private requested/verified where supported |
| Automated tests | Implemented | Local mock HTTP servers and unit tests; CI matrix targets Windows x64, Linux x64 and Linux ARM64 |
| Live provider acceptance | Outstanding | Requires owner-authorized Garmin and Strava accounts; CI cannot prove provider-side acceptance |

### Current architecture

- `MainWindow` owns the independent sync services and connects them to the
  Integrations screen, Activities list, activity result and activity-completion
  hooks.
- `GarminSyncService` and `StravaSyncService` serialize upload queues,
  persist provider state and handle token refresh/retry boundaries.
- `WorkoutRepository` stores separate provider preferences, encrypted
  credential bundles and upload states. Disconnecting one provider does not
  disconnect the other.
- `FitExporter` is the shared source of FIT activity payloads for local
  export and provider uploads. `FitImporter` imports supported FIT workouts;
  `ZwoImporter` imports supported ZWO workouts.
- The Activities list presents separate Garmin and Strava state indicators
  and exposes manual upload/re-upload actions.

### Important operational caveats

1. Garmin remains an unofficial private-endpoint integration. It is not the
   Garmin Partner Activity Upload API and can break without notice.
2. Strava uses the official API but requires the user's own Strava application
   credentials and `activity:write` permission.
3. Application-level AES-256-GCM currently uses an embedded key. It is not
   equivalent to OS-backed secret storage.
4. Mock tests do not constitute live account acceptance. No claim of live
   Garmin/Strava success should be made until an authorized owner completes
   the acceptance test.
5. The app records locally first; provider/network failure must not discard the
   locally saved activity.

---

## Implementation status — current branch

“Implemented” means code is present and builds; it does not imply successful live Garmin service validation.

| Capability | Current state | Evidence / remaining work |
|---|---|---|
| FIT activity encoder | Implemented | `FitExporter::encodeActivity()` and `writeFile()` produce an in-memory FIT activity with file ID, device info, records, lap/session/activity messages and CRCs. Add independent FIT SDK/profile validation and broader fixture tests. |
| Garmin unofficial authentication | Standalone class; unverified live | `GarminConnectAuth` performs SSO, CSRF, password submission, MFA continuation, service-ticket exchange, OAuth1-to-OAuth2 exchange, profile verification and OAuth2 refresh. Compare edge cases against the Python reference and test with mocked responses. |
| Garmin FIT upload transport | Standalone class; unverified live | `GarminConnectUploader` posts multipart FIT data to the private import endpoint, validates FIT framing/CRCs, classifies common HTTP failures and attempts a follow-up Private visibility update. Import polling and realistic response fixtures remain. |
| Secret encryption | Implemented | `GarminSecretStore` uses AES-256-GCM (Windows BCrypt; OpenSSL EVP elsewhere), random per-encryption nonce and authenticated context. Unit tests cover round-trip, nonce uniqueness, tampering and context mismatch. The embedded application key is extractable from the binary; this is not strong key isolation. |
| Secret persistence | Repository layer implemented | `WorkoutRepository::saveGarminSecrets/loadGarminSecrets/clearGarminSecrets` stores an encrypted JSON envelope in SQLite settings. The complete auth lifecycle is not yet connected to this persistence layer. |
| Per-activity upload state | Repository support implemented | `activity_uploads` stores status, remote ID, privacy flag, attempts, error and timestamps. The end-to-end UI/activity workflow is not yet wired. |
| Preferences | Repository support implemented | Auto-upload, Private preference and legal-acceptance timestamp are persisted. No completed Integrations settings UI currently exposes them. |
| Integrations UI / login / MFA | Not implemented | No complete Garmin account configuration screen or user-facing MFA flow is connected to the main window. |
| Manual and automatic activity upload | Not implemented end-to-end | Activity completion, Activities list and result screen do not yet invoke the uploader and expose retry/status actions. |
| Automated validation | Partial | Cross-platform CI (Windows x64, Linux x64, Linux ARM64) is green for the current branch; dedicated tests currently cover secret-store behavior. There is no live Garmin login/upload proof. |

### Architectural decisions that have changed

1. **Authentication is not official PKCE.** The initial proposal assumed Garmin Developer Program OAuth 2.0 PKCE. The implementation instead ports the working Kinetiqo Python unofficial flow: Garmin SSO credentials and MFA, service ticket, OAuth1 preauthorization, OAuth2 bearer exchange and refresh. This is a private, undocumented flow and may break without notice.
2. **Upload is not the official Partner Activity Upload API.** The current uploader targets Garmin Connect's private import endpoint `https://connectapi.garmin.com/upload-service/upload/.fit`, using a bearer token and Garmin-client-style headers. Partner approval and official API credentials are not part of this implementation.
3. **Credential protection is AES-256-GCM with an embedded application key.** The original DPAPI/libsecret/keychain proposal was not implemented. The current cross-platform implementation encrypts a JSON bundle before writing it to SQLite, but the key is recoverable from the executable. Treat this as protection against casual database inspection only.
4. **No OS browser/loopback OAuth redirect is needed in this flow.** Login and MFA are handled by the Qt network session. The same in-memory cookie session must survive the MFA challenge.
5. **The service classes and repository primitives precede UI integration.** The Integrations screen, login controls, upload actions, activity indicators and automatic completion hook remain target work, not completed functionality.
6. **Upload acceptance and import completion are distinct.** The client must handle Garmin's asynchronous import processing where applicable; an HTTP success alone must not be presented as a completed activity import.


## 1. Executive Summary

Kinetiqo Trainer records indoor cycling sessions into SQLite and now has a FIT activity encoder (`FitExporter`) plus standalone unofficial Garmin authentication and upload classes. The current branch also has encrypted secret-store and repository upload-state primitives. These components are not yet connected to a complete user-facing upload workflow; manual browser upload remains the usable fallback.

The target experience remains an end-to-end **Garmin Connect Integration**:

1. **New "Integrations" screen** accessible from a `button_integration.png` icon next to **Device setup** in the main top bar.
2. **Database-backed Garmin configuration & credentials** (API key / Client ID, optional secret, OAuth tokens, preferences) stored in SQLite (`kinetiqo-trainer.sqlite`), with OS-level secret protection where available.
3. **Custom toggle switches** for **"Automatically upload to Garmin once activity completes"** and **"Private"**, using the custom pill-toggle visual design.
4. **OAuth 2.0 PKCE browser authorization flow** (handling first login, MFA/CAPTCHA safely in the user's system browser, token refresh, and revocation).
5. **Upload pipeline & failure recovery** backed by per-activity upload state in SQLite, clear status indicators in **Activities** and **Activity result**, and one-click manual upload / re-upload.
6. **Garmin brand assets & legal compliance**, including the white + `#007CC3` blue-triangle Garmin logo (`design/white/garmin_logo.png`), attribution, and user consent terms.

---

## 2. Garmin API Reality Check & Library Selection

### 2.1 Garmin Connect Developer Program vs. Upload Capabilities

Before implementation, it is critical to account for how Garmin structures its official APIs:

| API / Mechanism | Direction | Auth & Access | Notes for Kinetiqo Trainer |
|---|---|---|---|
| **Garmin Connect Developer Program — Activity API** (`apis.garmin.com`) | **Garmin → App** (Inbound) | OAuth 2.0 PKCE (Consumer Key + Secret) | Designed primarily for reading summaries and downloading `.FIT`/`.GPX`/`.TCX` files synced from Garmin hardware. Standard Starter/Personal tiers do **not** automatically expose an open activity-upload endpoint. |
| **Garmin Connect Developer Program — Training API** | **App → Garmin** (Outbound) | OAuth 2.0 PKCE (Partner/Business tier) | Pushes *planned* structured workouts (JSON schema) to the Garmin Connect Calendar — **not** completed `.FIT` activity files. |
| **Garmin Partner Activity Upload API** (Partner / Approved Ecosystem Tier, e.g. Zwift, TrainerRoad, MyWhoosh) | **App → Garmin** (Outbound `.FIT`) | OAuth 2.0 PKCE (`Bearer` token, `multipart/form-data`) | Official route for third-party indoor cycling apps to push completed `.FIT` activity files into a user's Garmin Connect account. Requires Garmin Developer Program application & partner approval. |
| **Garmin Connect Web/Mobile Import Endpoint** (unofficial / personal automation pattern, e.g. `garth` / `python-garminconnect`) | **App → Garmin** (Outbound `.FIT`) | Garmin SSO session / OAuth1+OAuth2 mobile exchange | Used by community tools (`connect.garmin.com/modern/proxy/upload-service/upload/fit`). Fragile against Cloudflare/Akamai anti-bot checks, MFA changes, and Garmin Terms of Service for distributed commercial/public software. |

> **Current implementation:** the branch uses the unofficial SSO + OAuth1/OAuth2 session flow and Garmin Connect's private FIT import endpoint. The official Developer Program / Partner API remains a separate future option and would require Garmin approval and a distinct auth/transport implementation. Keep the provider boundary clean so the unofficial client can be replaced if an official upload API becomes available.

### 2.2 Authorization Scope Clarification (Cloud vs. ANT+ / BLE)

- **ANT+ USB dongles & BLE sensors require NO Garmin cloud authorization.** `SensorManager` and `antplus-bridge` operate 100% locally and offline over USB (`libusb`/`rusb`) and OS Bluetooth stacks.
- **Garmin OAuth authorization is required only for Garmin Connect cloud uploads.** Users who ride offline or only export local `.fit` files can continue using all workout and sensor features without signing in to Garmin.

### 2.3 C++ / Qt Library Recommendation

Because Kinetiqo Trainer is a **C++20 / Qt 6.8** desktop application (`CMakeLists.txt` currently links `Qt6::Widgets`, `Qt6::Sql`, `Qt6::Xml`, `Qt6::Bluetooth`, and `build.ps1` deploys a curated minimal Qt runtime):

- **Recommended approach — Native Qt 6 (`Qt6::Network` + optional `Qt6::NetworkAuth`):**
  - Use **`QNetworkAccessManager` + `QHttpMultiPart`** (from `Qt6::Network`) for `.FIT` multipart uploads and JSON API calls.
  - Implement **OAuth 2.0 Authorization Code Flow with PKCE** directly using `QCryptographicHash::Sha256`, `QRandomGenerator`, `QTcpServer` (local loopback redirect listener), `QDesktopServices::openUrl()`, and `QNetworkAccessManager` — or link **`Qt6::NetworkAuth`** (`QOAuth2AuthorizationCodeFlow`). Implementing the ~150-line PKCE + loopback handler directly on `Qt6::Network` + `QTcpServer` avoids adding another Qt module dependency while keeping total control over error messages, timeouts, and custom headers.
  - **Deployment impact:** Adding `Qt6::Network` adds only `Qt6Network.dll` (note: `windeployqt` already detects `Qt6Network` in `build.ps1`!) and OpenSSL/Schannel TLS backends, keeping Windows ZIP and Linux AppImage builds self-contained with zero Python/Node runtime dependencies.

- **Reusing `FitExporter` (`src/fitexporter.h`, `src/fitexporter.cpp`):**
  - Currently `FitExporter::writeFile(const RecordedActivity &, const QString &path, QString *error)` encodes a `.FIT` file directly to disk.
  - Refactor `FitExporter` to expose `static QByteArray encodeActivity(const RecordedActivity &activity, QString *error = nullptr)` and have `writeFile(...)` call `encodeActivity(...)`.
  - `GarminUploader` can then upload the in-memory `QByteArray` directly via `QHttpMultiPart` without creating temporary files on disk.
  - **FIT metadata for Garmin Connect:** Ensure `file_id` (`manufacturer = development (255)` or assigned Garmin manufacturer ID, `product`, `serial_number`, `time_created`) and `session` (`sport = cycling (2)`, `sub_sport = indoor_cycling (6)`) are populated accurately so Garmin Connect recognizes Training Load, Intensity Minutes, and Power/HR metrics.

---

## 3. UI & Navigation Concept

All UI additions must follow `.agents/skills/kinetiqo-ui-sizing/SKILL.md` (Inter font, `FullscreenAmbientPage` three-zone skeleton, `AmbientDialog` dark Bayer-dithered background, `rgba(16, 16, 16, 195)` translucent cards with `1px solid rgba(255, 255, 255, 38)` borders, `20%` corner radius, transparent `button_*` icons with `ButtonGlowController`, and click sound `:/sounds/click.wav`).

### 3.1 Main Top Bar Entry Point

In `MainWindow::buildUi()` (`src/mainwindow.cpp`), place the **Integrations** button directly next to **Device setup** in the top-right action strip:

- **Right-to-left order:**
  1. `:/icons/button_quit.png` — Quit Kinetiqo Trainer
  2. `:/icons/button_settings.png` — Device setup
  3. **`:/icons/button_integration.png`** — **Integrations** *(new; asset already present in `design/white/button_integration.png`)*
  4. `:/icons/button_user.png` — User profile
  5. *(spacing)*
  6. `:/icons/button_results.png` — Activities
  7. `:/icons/button_workouts.png` — Workouts

- **Button behavior (`kinetiqo-ui-sizing`):**
  - Icon size: `7%` of screen height (`mainButtonIconSize`).
  - Rest state: white with transparent background; white hover glow via `ButtonGlowController`.
  - Optional connected indicator: stays white at rest (non-stateful `button_*` rule) or displays subtle `#69ff94` green glow only if made stateful—recommended to stay white at rest so it matches `button_settings.png` and `button_user.png`, while showing connection state cleanly inside the Integrations screen.

### 3.2 New "Integrations" Screen (`FullscreenAmbientPage`)

Opened via `MainWindow::openIntegrations()` using `FullscreenAmbientPage`:

- **Top 20% Safe Zone:**
  - Left: `:/icons/integration.png` (`7%` height, already present in `design/white/integration.png`) + bold white title `"Integrations"` (`7%` height, Inter ExtraBold `800`).
  - Right: `:/icons/left-arrow.png` Back button (`Esc` triggers Back).
- **Middle 60% Centered Zone (`~72%` screen width, two-column or centered card layout):**
  - **Left / Primary Provider Card — Garmin Connect:**
    - **Brand Header:** Official white-wordmark + `#007CC3` blue-triangle **Garmin** logo (`design/white/garmin_logo.png` → `:/icons/garmin_logo.png`), paired with a live connection status pill:
      - `Not configured` (gray `#9ea9ba`)
      - `Ready to connect` (amber/blue)
      - `Connected as <Display Name>` (green `#69ff94`)
      - `Re-authorization required` / `Error` (red `#ff647c`)
    - **API Credentials & Setup Fields:**
      - `Garmin API Key / Client ID` (text input, persisted in DB)
      - `Garmin Client Secret` (password-masked input with optional eye toggle, persisted securely)
      - `OAuth Redirect Port / URI` (read-only info or configurable port, default `http://127.0.0.1:48921/garmin/callback`)
      - `Upload Endpoint URL` (collapsible/advanced field defaulting to official Garmin upload URL so developer/sandbox environments can be tested)
    - **Action Row:**
      - **Save Credentials** (or auto-save on focus-out/Enter like User Profile)
      - **Connect with Garmin** (or **Reconnect** / **Disconnect** when already authorized)
      - **Test Connection** (verifies token validity before riding)
  - **Right / Preferences & Legal Card — Upload Behavior & Conditions:**
    - **Toggle 1:** `"Automatically upload to Garmin once activity completes"` (custom pill toggle switch)
    - **Toggle 2:** `"Private"` — `"Upload activities as Private (visible only to you on Garmin Connect)"` (custom pill toggle switch)
    - **Legal & Privacy Notice Box** (scrollable or concise summary + **"View full legal terms"** link/dialog):
      - Mandatory acknowledgment checkbox or inline acceptance before first OAuth sign-in (see Section 8).
- **Bottom 20% Safe Zone:**
  - Bottom-left: Concise contextual status text (e.g., `"Connected to Garmin Connect · Auto-upload enabled · Private rides"` or validation/OAuth error in `#ff647c`).
  - Bottom-right: `:/icons/button_question.png` (Garmin setup & API key guide) and optionally `:/icons/button_reload.png` (Refresh token / sync status check).

### 3.3 Custom Pill Toggle Switch Design (`ToggleSwitch`)

For both **"Automatically upload to Garmin once activity completes"** and **"Private"**, implement a custom `ToggleSwitch` (`QAbstractButton`, checkable) matching the attached toggle design:

- **Assets prepared in `design/white/`:**
  - **`design/white/toggle_off.png`** (converted from uploaded OFF asset): pill-shaped outline track with a **hollow ringed circle knob on the left**.
  - **`design/white/toggle_on.png`** (converted from uploaded ON asset): pill-shaped outline track with a **solid filled circle knob on the right**.
- **Rendering options:**
  - Either render the high-DPI transparent PNGs tinted via `tintedIconPixmap()` (`#9ea9ba` for OFF, `#69ff94` or `#ffffff` with subtle glow for ON), **or** paint the exact geometry crisply with `QPainter` (smooth animated knob slide + ring-to-solid transition at any DPI).
- **Interaction & Sizing:**
  - Icon/switch height scaled relative to screen height (e.g. `qMax(28, qRound(screenH * 0.036))`), paired with `Inter` `font-weight: 700` label text and `:/sounds/click.wav` feedback on toggle.
  - Full row clickable (label + toggle) for effortless mouse/touch/keyboard (`Space`) operation.

---

## 4. Database Schema & Persistence (`WorkoutRepository`)

All integration settings, tokens, and per-activity upload records should live in `kinetiqo-trainer.sqlite` alongside `workouts` and `activities`, initialized in `WorkoutRepository::initialize()` and checked in `WorkoutRepository::verifyIntegrity()`.

### 4.1 `integrations` Table

```sql
CREATE TABLE IF NOT EXISTS integrations (
    provider          TEXT PRIMARY KEY,          -- 'garmin'
    enabled           INTEGER NOT NULL DEFAULT 0,
    api_key           TEXT NOT NULL DEFAULT '',  -- Garmin Consumer Key / Client ID
    api_secret_enc    TEXT NOT NULL DEFAULT '',  -- Protected secret (OS keychain ref or encrypted blob)
    redirect_uri      TEXT NOT NULL DEFAULT 'http://127.0.0.1:48921/garmin/callback',
    api_base_url      TEXT NOT NULL DEFAULT '',  -- Optional override for sandbox/testing
    access_token_enc  TEXT NOT NULL DEFAULT '',
    refresh_token_enc TEXT NOT NULL DEFAULT '',
    token_expires_at  INTEGER NOT NULL DEFAULT 0, -- Unix epoch seconds
    remote_user_id    TEXT NOT NULL DEFAULT '',
    remote_user_name  TEXT NOT NULL DEFAULT '',
    auto_upload       INTEGER NOT NULL DEFAULT 0, -- 1 = auto-upload on activity finish
    upload_private    INTEGER NOT NULL DEFAULT 1, -- 1 = mark uploaded activity Private
    legal_accepted_at INTEGER NOT NULL DEFAULT 0, -- Unix epoch when user accepted terms
    updated_at        INTEGER NOT NULL DEFAULT 0
);
```

### 4.2 `activity_uploads` Table

Separating upload history from `activities` avoids bloating the core activity table, preserves data if an upload is retried multiple times, and scales cleanly to future providers (e.g., Strava, Intervals.icu).

```sql
CREATE TABLE IF NOT EXISTS activity_uploads (
    id                INTEGER PRIMARY KEY AUTOINCREMENT,
    activity_id       INTEGER NOT NULL,
    provider          TEXT NOT NULL,              -- 'garmin'
    status            TEXT NOT NULL DEFAULT 'none', -- 'none'|'pending'|'uploading'|'uploaded'|'failed'
    remote_activity_id TEXT NOT NULL DEFAULT '',  -- Garmin internal/external activity ID
    is_private        INTEGER NOT NULL DEFAULT 1,
    attempt_count     INTEGER NOT NULL DEFAULT 0,
    last_error        TEXT NOT NULL DEFAULT '',
    last_attempt_at   INTEGER NOT NULL DEFAULT 0,
    uploaded_at       INTEGER NOT NULL DEFAULT 0,
    UNIQUE(activity_id, provider),
    FOREIGN KEY(activity_id) REFERENCES activities(id) ON DELETE CASCADE
);
```

### 4.3 Credential Security — implemented approach and limitations

- **Implemented:** serialize the Garmin secret/token bundle as compact JSON, encrypt it with AES-256-GCM, then Base64-store the authenticated envelope in the SQLite settings table (`garmin/credentials_v1`). Windows uses BCrypt CNG; Linux uses OpenSSL EVP.
- **Key limitation:** the current 256-bit application key is embedded in the binary. It is not equivalent to DPAPI, libsecret, KWallet or a hardware-backed key. Anyone who can reverse-engineer the executable can recover the key and decrypt the database. Do not claim strong protection against a local attacker.
- Never log `api_secret`, `access_token`, `refresh_token`, or authorization `code` values via `qDebug()` / `qInfo()` / `qWarning()` (important since Kinetiqo supports `--log-level DEBUG` file logging).

---

## 5. First Login, Authorization & Token Lifecycle

### 5.1 First-Time Setup & Login Flow

```
User (Integrations UI)        Kinetiqo Trainer (Qt6)        System Browser         Garmin OAuth Server
        |                              |                           |                       |
        |-- Enter API Key + Accept --->|                           |                       |
        |-- Click "Connect Garmin" --->|                           |                       |
        |                              |-- Start QTcpServer        |                       |
        |                              |   (127.0.0.1:<port>)      |                       |
        |                              |-- Gen code_verifier +     |                       |
        |                              |   SHA256 code_challenge   |                       |
        |                              |-- openUrl(auth_url) ----->|                       |
        |                              |                           |-- User signs in ----->|
        |                              |                           |   (handles MFA/2FA)   |
        |                              |                           |<-- Redirect ?code=...-|
        |                              |<-- GET /garmin/callback --|                       |
        |                              |-- 200 OK "You may close"->|                       |
        |                              |                           |                       |
        |                              |-- POST /token (code + code_verifier) ------------>|
        |                              |<-- access_token + refresh_token ------------------|
        |                              |-- Save encrypted tokens + profile to SQLite       |
        |<-- Show "Connected" ---------|                           |                       |
```

1. **Pre-flight validation (target UI):** require account credentials and `legal_accepted_at > 0` before login. The current class accepts email/password directly and does not yet enforce a completed UI consent flow.
2. **Current unofficial login:** `GarminConnectAuth` obtains the public OAuth consumer document, fetches SSO sign-in/CSRF state, posts credentials in a Qt network session and retains cookies for MFA continuation.
3. **MFA:** the UI must collect the challenge code and call `submitMfa()` on the same live auth object. MFA is not resumable after application restart.
4. **OAuth exchange:** the class exchanges the service ticket for OAuth1 credentials, then OAuth2 bearer credentials, verifies the profile and can refresh using the stored OAuth1 token. This is not the official PKCE redirect flow.

### 5.2 Token Refresh, Expiration & Disconnect

- **Proactive refresh (required integration):** before any upload, check token expiry and call `GarminConnectAuth::refresh()` using the persisted OAuth1 credentials. The caller must persist updated tokens on `tokensUpdated` and handle refresh failure before retrying.
- **Expired / Revoked Refresh Token (`HTTP 401` / `invalid_grant`):**
  - Clear invalid tokens, set status to `Re-authorization required`, mark the upload attempt as `failed` with `"Garmin session expired — open Integrations to reconnect"`, and preserve the local activity so the user can retry after reconnecting.
- **Disconnect button:**
  - Prompts with `ConfirmOverlay` (`"Disconnect your Garmin Connect account? Saved local activities will remain on this device."`).
  - Calls Garmin's token revocation endpoint (if supported by the API tier) and wipes `access_token_enc`, `refresh_token_enc`, `token_expires_at`, `remote_user_id`, and `remote_user_name` from SQLite.

---

## 6. Upload Pipeline, Privacy Flag & Error Handling

### 6.1 Automatic & Manual Upload Flow (`GarminSyncService`)

1. **Local-first guarantee (`MainWindow::finishCurrentActivity`):**
   - Always persist the ride into SQLite `activities` **first** (`m_repository.addActivity(...)`). Network errors must never block saving or corrupt local data.
2. **Triggering:**
   - **Automatic:** Immediately after `addActivity` succeeds, if `auto_upload == 1` and Garmin tokens exist, enqueue `activityId` in `GarminSyncService`.
   - **Manual / Re-upload:** Triggered from **Activities** table or **Activity result** screen; runs the same idempotent upload pipeline.
3. **FIT Payload Generation:**
   - Load `RecordedActivity` from `m_repository.activityById(activityId)` and encode via `FitExporter::encodeActivity(activity)`.
   - Validate non-empty payload and valid `.FIT` header/CRC before sending.
4. **Applying the "Private" Setting:**
   - When `upload_private == 1`:
     - Pass the privacy/visibility flag in the upload request metadata if supported by the Garmin upload endpoint **or**, if Garmin creates the activity with the account's default visibility, issue a follow-up `PUT` visibility update (`accessControlRuleDTO: { "typeKey": "private" }`) once `remote_activity_id` is returned.
     - Store `is_private = 1` in `activity_uploads` and reflect it in the tooltip/details; if the upload succeeded *but* the privacy update step failed, warn the user explicitly (`"Uploaded, but failed to set Private visibility — please verify on Garmin Connect"`).
5. **Idempotency & Duplicate Prevention:**
   - Send a deterministic external identifier (e.g., `kinetiqo-<activity_id>-<started_at>`).
   - If Garmin responds `409 Conflict` / `"Duplicate activity"`, treat it cleanly: store `status = 'uploaded'` (or show `"Already exists on Garmin Connect"`) rather than endlessly retrying.
6. **Retry & Error Classification:**
   - **Network timeout / 5xx:** Mark `failed` with actionable message (`"Network unreachable — check connection and retry"`). Optional background retry on next app launch for `pending` items.
   - **HTTP 401 / 403:** `"Garmin authorization expired or lacks upload permission"`.
   - **HTTP 400 / 422:** `"Garmin rejected FIT file: <server message>"`.
   - **HTTP 429:** `"Garmin rate limit reached — try again later"`.

---

## 7. Activity Status Visibility & Re-upload UX

The user must immediately see whether a ride reached Garmin Connect and be able to upload or re-upload without hunting through menus.

### 7.1 Activities List (`m_activityTable` on Home Screen)

Add a compact status/action column (between the timestamp column and `Download .FIT`), keeping the borderless dark-glass aesthetic:

| State | Visual Indicator | Tooltip | Click Action |
|---|---|---|---|
| **`uploaded`** | Green checkmark / Garmin badge (`#69ff94`) | `"Uploaded to Garmin Connect (Private) · <YYYY-MM-DD HH:mm>"` | Opens confirmation to **Re-upload** (or opens Activity Result) |
| **`uploading` / `pending`** | Animated or highlighted sync icon (`#65d8ff`) | `"Uploading to Garmin Connect…"` | Shows progress / no-op |
| **`failed`** | Red warning/retry icon (`#ff647c`) | `"Garmin upload failed: <last_error>. Click to retry."` | Immediately triggers **Retry upload** |
| **`none`** (when Garmin connected) | Muted gray upload icon (`#9ea9ba`) | `"Not uploaded to Garmin Connect — click to upload"` | Triggers **Upload to Garmin** |

*(When Garmin is not configured/connected, show no clutter or a subtle muted indicator only for previously uploaded/failed records.)*

### 7.2 Activity Result Screen (`MainWindow::openActivityResult`)

Currently the bottom bar of `openActivityResult` has `statusLbl` on the left and `Download .FIT` (`downloadBtn`) on the right. Extend it cleanly:

- **Status line (`statusLbl` / secondary Garmin pill):**
  - Displays current Garmin status alongside recording info, e.g.:
    - `"Garmin Connect: Uploaded (Private) on 2026-12-06 19:22"` (`#69ff94`)
    - `"Garmin Connect: Failed — <last_error>"` (`#ff647c`)
    - `"Garmin Connect: Not uploaded"` (`#9ea9ba`)
- **Action button next to `Download .FIT`:**
  - Label adapts to state:
    - `"Upload to Garmin"` (when `none`)
    - `"Retry Garmin Upload"` (when `failed`, highlighted `#ff647c` or `#007CC3`)
    - `"Re-upload to Garmin"` (when `uploaded`; asks `"This activity was already uploaded to Garmin Connect. Upload again?"` via `ConfirmOverlay` before sending)
    - `"Uploading…"` (disabled while request is in flight)
  - If Garmin is not yet connected, clicking the button explains `"Connect your Garmin account in Integrations first"` and offers a quick jump to `openIntegrations()`.

### 7.3 Post-Ride Feedback on Activity Execution Screen (`ActivitySessionWidget`)

When finishing a ride while staying on the HUD (`returnToLibrary == false`), update the bottom status message briefly when auto-upload completes (`"Saved locally & uploaded to Garmin Connect"` or `"Saved locally · Garmin upload failed (retry from Activities)"`).

---

## 8. Garmin Brand Asset & Legal Conditions

### 8.1 Prepared Logo & Icon Assets

The following assets have been prepared in `design/white/` (ready to register in `resources.qrc` during implementation):

| Asset Path | Purpose | Visual Spec |
|---|---|---|
| `design/white/button_integration.png` | Top-bar navigation button next to Device setup | Existing circular white button icon |
| `design/white/integration.png` | Integrations screen top-left `7%` header icon | Existing white integration icon |
| `design/white/garmin_logo.png` | Official Garmin Connect card header logo | **Prepared from `Garmin_2024_logo.svg`**: pure white `#FFFFFF` wordmark & `®` with Garmin Blue **`#007CC3`** triangle delta on transparent background (`976×264` RGBA PNG) |
| `design/white/toggle_off.png` | Custom switch OFF state | **Prepared from user design**: pill track with hollow ring knob on left (`800×800` white-on-transparent PNG) |
| `design/white/toggle_on.png` | Custom switch ON state | **Prepared from user design**: pill track with solid circle knob on right (`800×800` white-on-transparent PNG) |

### 8.2 Trademark, Brand & Legal Requirements

Before shipping Garmin integration to end users, Kinetiqo Trainer must satisfy these legal and brand requirements:

1. **Garmin Brand Guidelines Compliance:**
   - Download and verify the official partner asset pack from the Garmin Developer Portal (`developer.garmin.com/gc-developer-program/brand-guidelines/garmin-logo/`) once enrolled in the Garmin Connect Developer Program.
   - **Do not** distort, recolor the `#007CC3` delta triangle, animate, or crop the Garmin wordmark/triangle lockup. Maintain required clear space around the logo.
   - Only display the Garmin logo in direct context of the Garmin integration and Garmin-connected data — never as a decorative badge or implied endorsement.
2. **Mandatory Attribution & Non-Affiliation Disclaimer:**
   - Display on the **Integrations** screen (and in **Help / About**):
     > *"GARMIN® and the Garmin logo are registered trademarks of Garmin Ltd. or its subsidiaries. Kinetiqo Trainer is an independent application and is not affiliated with, sponsored by, or endorsed by Garmin Ltd."*
3. **Explicit User Consent & Data Transfer Notice (GDPR / Privacy):**
   - Before initiating the first OAuth login, the user must confirm:
     - Activity files (`.FIT` telemetry: power, heart rate, cadence, speed, distance, timestamps, and workout name) will be transmitted to Garmin Connect servers over HTTPS when auto-upload is enabled or when manual upload is triggered.
     - Once uploaded, the data is governed by **Garmin's Privacy Policy** and **Garmin Connect Terms of Use**.
     - Users retain local copies in SQLite and can disconnect or revoke OAuth access at any time from the **Integrations** screen or their Garmin Account Management portal.
4. **API Terms & Distribution Rules:**
   - Comply with the **Garmin Connect Developer Program Agreement** (no sharing/exposing Consumer Secret to unauthorized third parties; follow rate limits; remove cached tokens on disconnect).
   - If the app is distributed open-source without an embedded partner key, document clearly how a developer or self-hoster supplies their own Consumer Key / Client ID in the Integrations screen, and never commit real production Consumer Secrets into Git.
5. **Health & Fitness Disclaimer:**
   - Training metrics (power, TSS, IF, heart rate zones) and synced activities are provided for informational and fitness tracking purposes only and are not medical advice.

---

## 9. Revised Implementation Roadmap

### Completed foundation
- FIT activity encoding is implemented through `FitExporter::encodeActivity()` and `writeFile()`.
- Repository support exists for Garmin preferences, encrypted secret bundle persistence and per-activity upload state.
- AES-256-GCM secret-store implementation and focused unit tests are present.
- Standalone unofficial SSO/OAuth1/OAuth2 authentication and multipart FIT uploader classes are present.
- Current branch builds successfully in CI for Windows x64, Linux x64 and Linux ARM64.

### Remaining work (in priority order)
1. **Authentication hardening:** add deterministic mocked tests for SSO, CSRF, MFA, service-ticket parsing, OAuth1 signing, OAuth2 exchange, profile verification, refresh, timeouts and malformed responses. Compare behavior against the Python reference. Handle escaped ticket encodings and token expiry edge cases.
2. **Upload completion semantics:** implement Garmin import polling / pending-result handling, duplicate response fixtures, robust remote ID extraction, privacy update verification and retry-safe state transitions. An accepted POST must not be treated as a completed import until Garmin confirms it.
3. **Application integration:** implement the Integrations screen, email/password fields, MFA prompt, connection state, legal acknowledgement, Private and auto-upload toggles, encrypted token restore/save, reconnect and disconnect.
4. **Activity workflow:** wire manual upload/re-upload from activity result and Activities views; add automatic upload after local persistence; expose status, progress, failure reason and retry. Local save must always succeed independently of network availability.
5. **FIT correctness:** validate generated files with an independent Garmin FIT SDK/profile parser and representative indoor-ride fixtures; verify required fields, timestamps, invalid sensor sentinels, units and summaries.
6. **Cross-platform validation:** retain Windows x64, Linux x64 and Linux ARM64 builds; expand CI to execute all relevant tests on each platform.
7. **Live acceptance test:** the user must authorize a real Garmin account and complete a test upload. Until this succeeds, the integration remains technically unverified against Garmin's live service.

### Future official API path
If Garmin grants Kinetiqo Trainer access to the official Partner Activity Upload API, implement it as a separate supported provider transport with Garmin-approved OAuth and scopes. Do not silently conflate it with or label the current private endpoint as official.