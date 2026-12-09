# Kinetiqo Trainer — Google Play publishing and signing

> **Status:** CI can build signed multi-ABI AABs for manual Play Console upload when the protected release environment is configured. No Play Console app or release has been created.
> **Scope:** Google Play developer account, Android upload keystore, Play App Signing, first AAB upload, and later GitHub Actions release setup.
> **Related concept:** [Android and Google TV port](android-port.md)

## 1. The keys and accounts involved

Google Play publishing does not use one generic "Android publishing key". There are separate credentials:

| Item | Purpose | Who controls it? | Needed when |
|---|---|---|---|
| Google Play developer account | Owns the app listing and releases | App owner | Before creating the Play listing |
| Upload keystore and private key | Signs each AAB uploaded to Play | Kinetiqo maintainer | Every release upload |
| Play app-signing key | Signs APKs delivered to users | Google Play, when using Play App Signing | Configured during first release |
| Play Developer API service-account key (optional) | Lets CI upload releases/manage tracks through the Play Developer API | Kinetiqo maintainer / Google Cloud project | Only when automating Play Console upload |

The upload keystore is a Java keystore file (.jks). It is not an API key and it is not the ANT+ network key. The private key and passwords must never be committed to Git, included in public build artifacts, or printed in CI logs.

**Recommendation:** use Play App Signing and let Google generate and protect the app-signing key. Keep a separate Kinetiqo upload key. This gives us a recoverable upload-key reset path without losing the app's long-term distribution identity.

For a new Play app, current Play Console onboarding enrolls the app in Play App Signing. Google manages the app-signing key; the developer signs the uploaded AAB with the upload key.

## 2. Google-side setup — step by step

### Step 1 — Create the Google Play developer account

1. Sign in with the Google account that should own Kinetiqo Trainer's Play listing: https://play.google.com/console/
2. Start the developer-account registration.
3. Choose the account type that reflects who will publish and own the app:
   - **Personal** if this is an individual developer account.
   - **Organization** if the app is published on behalf of a registered business or legal entity.
4. Complete Google's identity and contact verification steps. The requested evidence differs by account type and country.
5. Review and accept the current Developer Distribution Agreement and pay the registration fee shown by Google during signup.
6. Enable strong account security, including 2-Step Verification. Keep owner/admin access limited to trusted people.

Do not choose an account type just for convenience: the account type and verification details should accurately represent the publisher. Google may require additional verification before production publishing.

Official starting point: https://support.google.com/googleplay/android-developer/answer/6112435

### Step 2 — Create the Kinetiqo Trainer app entry

After the developer account is active:

1. Open Play Console and select **Create app**.
2. App name: **Kinetiqo Trainer** (display name can be changed later).
3. Default language: choose the initial store-listing language; additional translations can be added later.
4. App or game: choose **App**.
5. Free or paid: choose the intended distribution model.
6. Enter a support contact email address that will be monitored.
7. Complete the required policy/export declarations and accept the Play App Signing terms.
8. Create the app.

**Important package-name decision:** the Android application ID/package name is permanent once the app is published. Choose it deliberately before producing the first release (for example, a reverse-domain identifier under a domain controlled by the publisher). Do not assume the desktop product name or GitHub repository name is an appropriate package ID. The current experimental CI setup uses separate provisional package IDs: org.kinetiqo.trainer for phone/tablet and org.kinetiqo.trainer.tv for TV. This implies separate Play app listings if we retain the split. Confirm the final IDs before creating either listing; changing a published package ID requires a new app.

Official guide: https://support.google.com/googleplay/android-developer/answer/9859152

### Step 3 — Create the upload keystore (on a trusted development machine)

Do this only after deciding the final Android application ID and publisher. Generate one long-lived upload keystore and keep a secure offline backup.

Install a current JDK so that keytool is available. Then run:

~~~bash
keytool -genkeypair -v -storetype JKS \
  -keystore kinetiqo-upload.jks \
  -alias kinetiqo-upload \
  -keyalg RSA \
  -keysize 3072 \
  -validity 10000
~~~

- Choose a strong, unique keystore password and key password; do not reuse your Google password.
- Enter accurate certificate-owner details as prompted.
- Store the resulting kinetiqo-upload.jks in an encrypted password manager/secure vault and in a separate encrypted backup.
- Never put the JKS file in the Git repository.

Google currently requires an RSA upload key of at least 2048 bits; 3072 bits is a suitable choice. Ensure the certificate validity extends beyond 22 October 2033.

Export the **public certificate only** (safe to upload to Play Console; it does not contain the private key):

~~~bash
keytool -export -rfc \
  -keystore kinetiqo-upload.jks \
  -alias kinetiqo-upload \
  -file kinetiqo-upload-certificate.pem
~~~

You will be prompted for the keystore password. Keep the PEM certificate available for Play Console registration or a future upload-key reset. The PEM is not a substitute for the private JKS.

To inspect the certificate and verify its alias/fingerprint:

~~~bash
keytool -list -v \
  -keystore kinetiqo-upload.jks \
  -alias kinetiqo-upload
~~~

### Step 4 — Configure Play App Signing on the first release

1. In Play Console, open the Kinetiqo Trainer app.
2. Open the first release flow under **Testing** (start with **Internal testing**) and create a release.
3. When Play Console asks about app signing, choose the recommended option to let Google Play generate and manage the app-signing key.
4. Continue with the Play App Signing terms and setup.
5. Upload an Android App Bundle (.aab) signed with the Kinetiqo upload key.
6. Complete the release as an internal-test draft or publish it to the internal testing track.

Google retains the app-signing private key and uses it to sign the APKs delivered to devices. We retain only the upload key. The upload certificate identifies our uploads; it is not the key that signs the APK installed by end users.

Do not choose an alternate app-signing-key migration/export path unless there is a specific cross-store signing requirement. Once a release has been rolled out to an open testing or production track, changing the app-signing key is constrained and can affect existing testers.

### Step 5 — Finish the Play Console app setup

The Play Console dashboard will show required tasks. Complete them before requesting wider distribution:

- Store listing: short and full description, app icon, screenshots, feature graphic where requested, contact details.
- App content: privacy policy URL, ads declaration, app access instructions if login is required, target audience, content rating questionnaire, and applicable declarations.
- Data safety: accurately declare data collected/shared by the actual Android app and its SDKs. Do not copy desktop disclosures without reviewing Android behavior.
- App category and tags.
- Countries/regions and pricing/distribution.
- Testing track and tester list.
- Target API level and other technical requirements currently enforced by Play Console.

New personal developer accounts may have mandatory closed-testing requirements before production access. Play Console will show the requirements applicable to the account; do not assume an internal test alone is sufficient.

### Step 6 — Verify the signing certificates

After the first bundle is accepted, open the app's **App integrity / Play app signing** page (the exact menu wording can change). Record the fingerprints for both:

- **Upload key certificate** — our local upload keystore.
- **App signing key certificate** — Google's distribution signing identity.

If Kinetiqo later uses Google APIs, OAuth restrictions, App Links or other services that validate Android signing identity, register the **Play app-signing certificate fingerprint** with those providers for the Play-distributed app. The upload certificate fingerprint is not a substitute. Keep the two fingerprints clearly labelled.

## 3. GitHub Actions AAB workflow

The regular Android CI creates short-lived self-signed APKs for ADB testing.
The manual `.github/workflows/build-android.yml` workflow can also build a
separately signed multi-ABI AAB for each current phone/TV package ID. It only
runs the AAB job for a manual dispatch from a `vMAJOR.MINOR.PATCH` tag with
**Build signed phone and TV AABs** enabled. The tag must match the application
major/minor in `version.txt`; the complete tag becomes `versionName` and the
workflow run number is `versionCode`. Start a new workflow run for each Play
upload because rerunning the same run reuses its code. The build verifies each
AAB signature and confirms all four ABI directories are present. It uploads
separate artifacts containing `kinetiqo-trainer-android-phone-multi-abi-<version>.aab`
and `kinetiqo-trainer-android-tv-multi-abi-<version>.aab` for manual Play
Console upload and does not upload them to Google or the ordinary GitHub Release.

Create a protected GitHub Actions environment named `android-play-release`.
Restrict allowed deployments to trusted version tags and require reviewer
approval. Add these environment-scoped secrets:

| Secret | Value |
|---|---|
| `ANDROID_UPLOAD_KEYSTORE_BASE64` | Base64 encoding of the binary upload `.jks` |
| `ANDROID_UPLOAD_KEYSTORE_PASSWORD` | Keystore password |
| `ANDROID_UPLOAD_KEY_ALIAS` | Upload-key alias |
| `ANDROID_UPLOAD_KEY_PASSWORD` | Private-key password |

Generate the base64 value locally and paste it directly into the secret field.
Never put the keystore or passwords in a workflow YAML file, commit, issue,
artifact, or log. The workflow decodes the keystore into a temporary runner
path, signs the AABs, and removes the temporary file on exit. The GitHub
environment must be protected before adding production signing secrets.

**Separate optional credential for automated Play uploads:** if we later use the Google Play Developer API (for example through Fastlane or Gradle Play Publisher), create a dedicated Google Cloud service account, enable the Google Play Android Developer API, invite that service-account email in Play Console with the minimum required app/release permissions, and store its JSON key as a separate GitHub secret. This service-account JSON is not the upload keystore and does not sign the AAB. We can initially upload manually and defer this credential until the release workflow is ready.

No signing secrets should be added to GitHub until the environment's allowed
deployment refs and required reviewers have been reviewed.

## 4. Recovery and operational rules

- Keep at least two encrypted backups of the upload keystore, stored separately.
- Keep the passwords in a password manager separate from the keystore backups.
- Restrict GitHub secret access to trusted release workflows.
- If the upload key is lost or compromised, generate a replacement key and request an **upload-key reset** in Play Console. Google can reset the upload key because Google retains the app-signing key.
- Never generate a new upload key for every release. Use the same upload keystore for the lifetime of the app unless a reset is needed.
- Never publish a private keystore or private-key password in GitHub.
- Increment Android versionCode for every uploaded bundle; it is separate from the desktop version string.

Official recovery guide: https://support.google.com/googleplay/android-developer/answer/9842756

## 5. Kinetiqo decisions still required before the first Play release

- Confirm the publisher identity and whether the Play account is personal or organization.
- Confirm and freeze the current phone and TV package/application IDs.
- Phone/tablet and Android TV use separate listings and current package IDs; confirm the IDs before first publication.
- Confirm the public support email and privacy-policy URL.
- Decide whether the first release is internal testing only or a wider beta.
- Configure and protect the `android-play-release` environment before adding upload-key secrets.
- Decide later whether Play upload automation is worth adding; manual upload is sufficient for the first internal test.

## Official references

- [Create and set up your app](https://support.google.com/googleplay/android-developer/answer/9859152)
- [Use Play App Signing](https://support.google.com/googleplay/android-developer/answer/9842756)
- [Sign your app — Android Developers](https://developer.android.com/studio/publish/app-signing)
- [Prepare your app for release](https://developer.android.com/studio/publish/preparing)
- [Google Play developer account registration](https://support.google.com/googleplay/android-developer/answer/6112435)
