#pragma once
#include "garminsyncservice.h"
#include "stravasyncservice.h"
#include "intervalsicusyncservice.h"
#include "sensormanager.h"
#include "workoutengine.h"
#include "workoutrepository.h"
#include "powermatch.h"
#include "speechservice.h"
#include "voicecoach.h"
#include "routerepository.h"
#include "routerideengine.h"
#include "terrain/terraincameracontroller.h"
#include <QMainWindow>
#include <QPointer>

class DebugConsole;
namespace Terrain3D { class TerrainPreparationService; }
class QTableWidget;
class QLabel;
class QPushButton;
class QStackedWidget;
class QComboBox;
class QWidget;
class DeviceStatusStrip;
class ActivitySessionWidget;
class ConfirmOverlay;
class QSplashScreen;
class HomeLibraryCard;

#include <array>

struct AmbientBlobSettings {
    QString colorHex;
    int intensityPct = 100; // 0-100%
};

struct AmbientMorphSettings {
    bool ambientEnabled = true;   // Show ambient cloud background (false = solid black for low-power devices)
    bool animatedEnabled = true;  // Animate ambient clouds (false = static clouds with random position)
    int blackOpacityPct = 80;     // 0-100% (80% = default, 100% = total dark)
    std::array<AmbientBlobSettings, 3> blobs = {{
        {QStringLiteral("#124DA5"), 100},
        {QStringLiteral("#5F1599"), 100},
        {QStringLiteral("#129191"), 100}
    }};
};

struct RouteRideOptions {
    bool reverse = false;
    bool simulationEnabled = true;
    double gradeScalePercent = 100.0;
    double maxUphillPercent = 15.0;
    double maxDownhillPercent = -8.0;
    int repeatCount = 1;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    MainWindow(QSplashScreen *startupSplash, QWidget *parent);
    QWidget *activeOverlayBlurTarget() const;
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    void recoverInterruptedRide();
    void buildUi();
    void refreshWorkouts();
    void refreshActivities();
    void refreshRoutes();
    void importGpxRoute();
    void openRoutePreview(qint64 routeId, const RouteRideOptions &initialOptions = {});
    void startRouteRide(qint64 routeId, const RouteRideOptions &options = {});
    void updateRouteRide(const RouteRideSnapshot &snapshot);
    void setLibrarySection(int section);
    void importWorkout();
    void editFtp();
    void openSelectedWorkout();
    void openSelectedActivity();
    void openWorkoutDetail(qint64 workoutId);
    void startWorkoutById(qint64 workoutId, bool autoStartWithCountdown = false);
    void openActivityResult(qint64 activityId);
    void downloadActivityFit(qint64 activityId);
    void uploadActivityToGarmin(qint64 activityId, bool confirmReupload = true);
    void uploadActivityToStrava(qint64 activityId, bool confirmReupload = true);
    void uploadActivityToIntervals(qint64 activityId, bool confirmReupload = true);
    void showLibraryConfirmOverlay(const QString &promptText, const std::function<void()> &onConfirm);
    void dismissLibraryConfirmOverlay();
    void finishCurrentActivity(bool returnToLibrary);
    void showLibrary();
    void updateExecution(const WorkoutSnapshot &snapshot);
    void updateSensorReadouts(const WorkoutTelemetry &telemetry);
    void openProfile();
    void openIntegrations();
    void openDeviceSetup();
    void openSetup();
    void open3DSetup();
    void openAppearance();
    void reloadVoicePhrases(const QString &locale);
    void openHelp();
    void updateIntegrationsButtonTooltip();
    void handleDebugCommand(const QString &command);
    AmbientMorphSettings loadMorphingSettings() const;
    bool saveMorphingSettings(const AmbientMorphSettings &settings, QString *error = nullptr);
    qint64 m_lastFinishedActivityId = 0;
    std::function<bool(const QStringList &, QString *, bool *)> m_previewRideCommandHandler;
    QPointer<QWidget> m_activePreviewTerrainView;
    QPointer<DebugConsole> m_debugConsole;
    Workout m_displayWorkout;
    WorkoutRepository m_repository;
    RouteRepository m_routeRepository;
    Terrain3D::TerrainPreparationService *m_terrainPreparation = nullptr;
    GpxRoute m_terrainSourceRoute;
    Terrain3D::TerrainCameraController m_terrainCamera;
    QElapsedTimer m_terrainCameraClock;
    bool m_terrainReverse = false;
    bool m_activeTerrainSceneReady = false;
    bool m_routeRefreshPending = false;
    int m_terrainLapIndex = -1;
    SpeechService m_speech;
    VoiceCoach m_voiceCoach;
    QElapsedTimer m_voiceClock;
    bool m_audioCoachEnabled = true;
    bool m_voiceCoachEnabled = false;
    QString m_voiceCatalogLocale;
    int m_voiceFtp = 200;
    GarminSyncService m_garminSync;
    StravaSyncService m_stravaSync;
    IntervalsIcuSyncService m_intervalsSync;
    WorkoutEngine m_engine;
    RouteRideEngine m_routeRideEngine;
    GpxRoute m_activeRoute;
    bool m_routeRideActive = false;
    bool m_routeRideSimulationEnabled = true;
    qint64 m_lastRouteId = 0;
    RouteRideOptions m_lastRouteOptions;
    SensorManager m_sensors;
    PowerMatchController m_powerMatch;
    qint64 m_lastPowerMatchTickMs = 0;
    int m_lastPowerMatchCommandWatts = 0;
    QStackedWidget *m_pages = nullptr;
    QWidget *m_libraryContent = nullptr;
    ConfirmOverlay *m_libraryConfirmOverlay = nullptr;
    QStackedWidget *m_libraryViews = nullptr;
    QLabel *m_librarySectionTitle = nullptr;
    QStackedWidget *m_workoutsStack = nullptr;
    QStackedWidget *m_activitiesStack = nullptr;
    QStackedWidget *m_routesStack = nullptr;
    QTableWidget *m_workoutTable = nullptr;
    QTableWidget *m_activityTable = nullptr;
    QTableWidget *m_routeTable = nullptr;
    HomeLibraryCard *m_workoutsCard = nullptr;
    HomeLibraryCard *m_activitiesCard = nullptr;
    HomeLibraryCard *m_routesCard = nullptr;
    QPushButton *m_libraryBackBtn = nullptr;
    QPushButton *m_quitBtn = nullptr;
    QPushButton *m_uploadWorkoutBtn = nullptr;
    QPushButton *m_importRouteBtn = nullptr;
    QPushButton *m_integrationsBtn = nullptr;
    int m_librarySection = -1; // -1 = Home, 0 = Workouts, 1 = Activities.
    QLabel *m_sensorStatus = nullptr;
    DeviceStatusStrip *m_deviceStatusStrip = nullptr;
    ActivitySessionWidget *m_activityPage = nullptr;
    QComboBox *m_sensorDevices = nullptr;
    QComboBox *m_antPlusDevices = nullptr;
};