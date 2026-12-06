# Kinetiqo Trainer — Garmin Connect Upload & Integration Concept

> **Document type:** Concept & architecture proposal  
> **Status:** Proposed — design & technical blueprint (not yet implemented)  
> **Primary objective:** Enable Kinetiqo Trainer to authenticate with Garmin Connect, upload recorded indoor cycling `.FIT` activities automatically or manually (with optional **Private** visibility), track per-activity upload outcomes, support re-upload from activity views, and comply with Garmin API, brand, and legal requirements.

---

## 1. Executive Summary

Kinetiqo Trainer already records 1 Hz indoor cycling sessions into SQLite (`activities` table via `WorkoutRepository`) and encodes compliant binary `.FIT` Activity files (`FitExporter` in `src/fitexporter.h` / `src/fitexporter.cpp`). Today, transferring a ride to Garmin Connect requires exporting a `.fit` file manually (`Download .FIT`) and uploading it through a web browser.

This concept defines an end-to-end **Garmin Connect Integration**:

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

> **Architectural takeaway:** Kinetiqo Trainer should implement the **official OAuth 2.0 PKCE + Multipart `.FIT` Upload client** as its primary architecture (configurable with the user/developer's Garmin Consumer Key / Client ID and endpoint), while keeping the transport behind a clean `GarminApiClient` interface.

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

### 4.3 Credential Security Considerations

- **Never store plaintext OAuth tokens or Client Secrets unencrypted in SQLite** if avoidable:
  - **Windows:** Encrypt `api_secret_enc`, `access_token_enc`, and `refresh_token_enc` with Windows DPAPI (`CryptProtectData` / `CryptUnprotectData` scoped to the current Windows user) and Base64-encode into SQLite.
  - **Linux:** Store secrets via `libsecret` / `qtkeychain` (GNOME Keyring / KWallet) with an encrypted local fallback if no keyring daemon is running.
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

1. **Pre-flight validation:** Ensure `api_key` is non-empty and `legal_accepted_at > 0` before launching OAuth.
2. **Loopback listener:** Bind `QTcpServer` to `QHostAddress::LocalHost` on a configured port (with fallback to ephemeral port if occupied, if redirect URI permits) with a 3-minute timeout and a **Cancel Authorization** button in the UI.
3. **PKCE + CSRF protection:** Generate a 64-byte cryptographically random `code_verifier` (`QRandomGenerator::system()`), derive `code_challenge = BASE64URL(SHA256(code_verifier))`, and validate the returned `state` parameter on callback.
4. **System browser advantage:** Opening the default browser ensures Garmin's **MFA / 2FA, passkeys, and anti-bot checks** work cleanly without embedding a heavy WebEngine (`QtWebEngine` is ~150+ MB and would bloat AppImage/Windows ZIP packages).

### 5.2 Token Refresh, Expiration & Disconnect

- **Proactive refresh:** Before any upload, if `QDateTime::currentSecsSinceEpoch() >= token_expires_at - 60`, use `refresh_token` to obtain a fresh `access_token` automatically.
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

## 9. Proposed Implementation Roadmap

1. **Phase 1 — FIT Memory Buffer & Repository Schema:**
   - Add `FitExporter::encodeActivity(const RecordedActivity &, QString *)`.
   - Add `integrations` and `activity_uploads` tables + CRUD methods to `WorkoutRepository`.
   - Add DPAPI (Windows) / secret-storage helper for tokens and API secrets.
2. **Phase 2 — Garmin OAuth & Upload Service:**
   - Enable `Qt6::Network` in `CMakeLists.txt` (and verify `build.ps1` / Linux AppImage packaging).
   - Implement `GarminSyncService` (PKCE OAuth via `QTcpServer` + `QDesktopServices`, token refresh, multipart `.FIT` upload, privacy `PUT`, status signals).
3. **Phase 3 — Integrations Screen & Assets:**
   - Register `garmin_logo.png`, `button_integration.png`, `integration.png`, `toggle_on.png`, `toggle_off.png` in `resources.qrc`.
   - Build `ToggleSwitch` widget and `MainWindow::openIntegrations()` (`FullscreenAmbientPage`).
   - Add `button_integration.png` next to `button_settings.png` in `MainWindow::buildUi()`.
4. **Phase 4 — Activity Status & Re-upload Controls:**
   - Wire auto-upload hook into `MainWindow::finishCurrentActivity()`.
   - Add Garmin upload status + retry/upload action to `m_activityTable` and `MainWindow::openActivityResult()`.
5. **Phase 5 — Verification:**
   - Unit tests for `FitExporter::encodeActivity()`, SQLite schema migration/integrity, PKCE challenge generation, and upload state transitions (mocked `QNetworkAccessManager`).
   - Verify Windows x64 (`build.ps1`), Linux x64, and Linux ARM64 compilation cleanly.
