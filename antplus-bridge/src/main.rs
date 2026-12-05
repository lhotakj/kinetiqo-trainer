use antplus::{
    AntDevice, DeviceData, DeviceId, DeviceType, DiscoveredDevice, Discovery, DiscoveryConfig,
    DiscoveryEvent, Session, SessionEvent,
};
use serde_json::{Value, json};
use std::{
    collections::HashMap,
    io::{self, BufRead, Write},
    sync::atomic::{AtomicU8, Ordering},
    thread,
    time::{Duration, Instant},
};
use tokio::sync::mpsc;

const INITIAL_TELEMETRY_TIMEOUT: Duration = Duration::from_secs(15);
const DATA_STALE_TIMEOUT: Duration = Duration::from_secs(8);
const ANT_VID: u16 = 0x0FCF;
const ANT_PID_USB2: u16 = 0x1008;
const ANT_PID_USBM: u16 = 0x1009;

fn list_ant_adapters() -> Vec<Value> {
    let mut adapters = Vec::new();
    let Ok(devices) = rusb::devices() else {
        return adapters;
    };
    for dev in devices.iter() {
        let Ok(desc) = dev.device_descriptor() else {
            continue;
        };
        if desc.vendor_id() != ANT_VID {
            continue;
        }
        let vid = desc.vendor_id();
        let pid = desc.product_id();
        let bus = dev.bus_number();
        let address = dev.address();
        let default_name = match pid {
            ANT_PID_USB2 => "ANT USB Stick 2",
            ANT_PID_USBM => "ANT USB-m Stick",
            _ => "ANT+ USB Receiver",
        };

        let mut name = default_name.to_string();
        let mut serial: Option<String> = None;
        let (available, status) = if pid != ANT_PID_USB2 {
            (false, format!("Unsupported PID {vid:04X}:{pid:04X} (only 0FCF:1008 is supported)"))
        } else {
            match dev.open() {
                Ok(handle) => {
                    if let Ok(langs) = handle.read_languages(Duration::from_millis(200)) {
                        if let Some(&lang) = langs.first() {
                            if let Ok(prod) = handle.read_product_string(lang, &desc, Duration::from_millis(200)) {
                                if !prod.trim().is_empty() {
                                    name = prod.trim().to_string();
                                }
                            }
                            if let Ok(ser) = handle.read_serial_number_string(lang, &desc, Duration::from_millis(200)) {
                                if !ser.trim().is_empty() {
                                    serial = Some(ser.trim().to_string());
                                }
                            }
                        }
                    }
                    match handle.claim_interface(0) {
                        Ok(()) => {
                            let _ = handle.release_interface(0);
                            (true, "Ready".to_string())
                        }
                        Err(rusb::Error::Busy) => (false, "In use by another app — close Garmin Express / Zwift".to_string()),
                        Err(rusb::Error::Access) => (false, "Blocked by driver or in use — close ANT+ apps or switch to WinUSB (see ? Help)".to_string()),
                        Err(e) => (false, format!("Cannot claim USB interface: {e}")),
                    }
                }
                Err(rusb::Error::Access) => (
                    false,
                    if cfg!(target_os = "windows") {
                        "Blocked by driver or in use — close ANT+ apps or switch to WinUSB (see ? Help)".to_string()
                    } else {
                        "Permission denied — add a udev rule for 0FCF:1008 (see ? Help)".to_string()
                    },
                ),
                Err(rusb::Error::Busy) => (false, "In use by another app — close ANT+ apps".to_string()),
                Err(e) => (false, format!("Cannot open USB device: {e}")),
            }
        };

        adapters.push(json!({
            "name": name,
            "vid": format!("{vid:04X}"),
            "pid": format!("{pid:04X}"),
            "bus": bus,
            "address": address,
            "serial": serial,
            "available": available,
            "status": status
        }));
    }
    adapters
}

fn describe_ant_usb_error(open_err: &str) -> (i32, String) {
    let mut found_sticks = Vec::new();
    if let Ok(devices) = rusb::devices() {
        for dev in devices.iter() {
            if let Ok(desc) = dev.device_descriptor() {
                if desc.vendor_id() == ANT_VID {
                    found_sticks.push(format!(
                        "{:04X}:{:04X} (bus {} addr {})",
                        desc.vendor_id(),
                        desc.product_id(),
                        dev.bus_number(),
                        dev.address()
                    ));
                }
            }
        }
    }
    if found_sticks.is_empty() {
        return (1, format!("ANT+ USB dongle unavailable: {open_err}"));
    }
    let has_unsupported_pid = found_sticks.iter().all(|s| !s.starts_with(&format!("{ANT_VID:04X}:{ANT_PID_USB2:04X}")));
    if has_unsupported_pid && found_sticks.iter().any(|s| s.starts_with(&format!("{ANT_VID:04X}:{ANT_PID_USBM:04X}"))) {
        return (
            3,
            format!(
                "ANT+ USB-m stick detected [{}], but current antplus-rs only opens PID 1008 ({open_err})",
                found_sticks.join(", ")
            ),
        );
    }
    let hint = if cfg!(target_os = "windows") {
        "Close other ANT+ apps (Garmin Express/Zwift), or switch the ANT USB Stick 2 driver to WinUSB using Zadig (see ? Help in Device setup)"
    } else {
        "On Linux, ensure a udev rule grants user read/write access to 0fcf:1008 and close other ANT+ apps"
    };
    (
        3,
        format!(
            "ANT+ USB dongle detected [{}] but could not be opened: {open_err}. {hint}",
            found_sticks.join(", ")
        ),
    )
}

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
#[repr(u8)]
enum LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Off = 4,
}

static MIN_LOG_LEVEL: AtomicU8 = AtomicU8::new(LogLevel::Debug as u8);

fn parse_log_level(raw: &str) -> LogLevel {
    match raw.trim().to_ascii_uppercase().as_str() {
        "DEBUG" | "DBG" => LogLevel::Debug,
        "INFO" => LogLevel::Info,
        "WARN" | "WARNING" => LogLevel::Warn,
        "ERROR" | "ERR" | "CRITICAL" | "CRIT" => LogLevel::Error,
        "OFF" | "NONE" => LogLevel::Off,
        _ => LogLevel::Debug,
    }
}

fn log_line(level: LogLevel, tag: &str, msg: &str) {
    if (level as u8) < MIN_LOG_LEVEL.load(Ordering::Relaxed) {
        return;
    }
    eprintln!("[{tag}] {msg}");
    let _ = io::stderr().flush();
}

fn emit(value: Value) {
    println!("{}", value);
    let _ = io::stdout().flush();
}

fn parse_key(value: &str) -> Result<[u8; 8], String> {
    let compact: String = value.chars().filter(|c| !c.is_ascii_whitespace() && *c != ':' && *c != '-').collect();
    if compact.len() != 16 { return Err("ANT+ network key must contain exactly 16 hexadecimal characters".into()); }
    let mut key = [0u8; 8];
    for (i, byte) in key.iter_mut().enumerate() {
        *byte = u8::from_str_radix(&compact[i * 2..i * 2 + 2], 16)
            .map_err(|_| "ANT+ network key contains a non-hexadecimal character".to_string())?;
    }
    Ok(key)
}

fn id_json(id: DeviceId) -> Value {
    json!({"deviceNumber": id.device_number, "deviceType": id.device_type, "transmissionType": id.transmission_type})
}

fn telemetry_json(data: DeviceData) -> Value {
    match data {
        DeviceData::Power(p) => json!({
            "power": p.instantaneous_power,
            "cadence": p.cadence,
            "heartRate": null
        }),
        DeviceData::FitnessEquipment(fe) => json!({
            "power": fe.instantaneous_power,
            "cadence": fe.cadence,
            "heartRate": fe.heart_rate
        }),
        DeviceData::HeartRate(hr) => json!({
            "power": null,
            "cadence": null,
            "heartRate": hr.heart_rate
        }),
    }
}

fn input_thread(tx: mpsc::UnboundedSender<Value>) {
    thread::spawn(move || {
        for line in io::stdin().lock().lines() {
            match line {
                Ok(line) => if let Ok(value) = serde_json::from_str::<Value>(&line) {
                    if tx.send(value).is_err() { break; }
                },
                Err(_) => break,
            }
        }
    });
}

async fn run_session(
    mut session: Session,
    wanted: DeviceId,
    commands_rx: &mut mpsc::UnboundedReceiver<Value>,
) -> Result<(AntDevice, bool), String> {
    emit(json!({"type":"status","text":"ANT+ sensor connected"}));
    log_line(LogLevel::Info, "INFO", &format!("ANT+ session active for {wanted}"));

    let connected_at = Instant::now();
    let mut last_data_at: Option<Instant> = None;

    loop {
        match commands_rx.try_recv() {
            Ok(command) => match command["command"].as_str().unwrap_or("") {
                "stop" => {
                    log_line(LogLevel::Info, "INFO", "Received stop during ANT+ session");
                    let device = session.disconnect().await.map_err(|e| format!("ANT+ disconnect: {e}"))?;
                    return Ok((device, false));
                }
                "disconnect" => {
                    log_line(LogLevel::Info, "INFO", "Received disconnect during ANT+ session");
                    let device = session.disconnect().await.map_err(|e| format!("ANT+ disconnect: {e}"))?;
                    emit(json!({"type":"disconnected","id":id_json(wanted),"reason":"Disconnected by user"}));
                    return Ok((device, true));
                }
                _ => {}
            },
            Err(mpsc::error::TryRecvError::Disconnected) => {
                log_line(LogLevel::Info, "INFO", "Stdin closed; tearing down ANT+ session");
                let device = session.disconnect().await.map_err(|e| format!("ANT+ disconnect: {e}"))?;
                return Ok((device, false));
            }
            Err(mpsc::error::TryRecvError::Empty) => {}
        }

        if let Some(event) = session.poll().await {
            match event {
                SessionEvent::DataReceived { data, .. } => {
                    if last_data_at.is_none() {
                        log_line(LogLevel::Info, "INFO", &format!("First ANT+ telemetry received from {wanted}"));
                    }
                    last_data_at = Some(Instant::now());
                    emit(json!({"type":"telemetry","data":telemetry_json(data)}));
                }
                SessionEvent::DeviceDisconnected { device_id } => {
                    log_line(LogLevel::Warn, "WARN", &format!("ANT+ search timeout disconnect for {device_id}"));
                    let device = session.disconnect().await.map_err(|e| format!("ANT+ disconnect: {e}"))?;
                    emit(json!({"type":"disconnected","id":id_json(device_id),"reason":"ANT+ search timeout"}));
                    return Ok((device, true));
                }
            }
        }

        let timed_out_reason = match last_data_at {
            Some(last) if last.elapsed() >= DATA_STALE_TIMEOUT => {
                Some("ANT+ telemetry lost (no packets for 8s)")
            }
            None if connected_at.elapsed() >= INITIAL_TELEMETRY_TIMEOUT => {
                Some("ANT+ sensor did not send telemetry within 15s")
            }
            _ => None,
        };
        if let Some(reason) = timed_out_reason {
            log_line(LogLevel::Warn, "WARN", &format!("{reason} for {wanted}"));
            let device = session.disconnect().await.map_err(|e| format!("ANT+ disconnect: {e}"))?;
            emit(json!({"type":"disconnected","id":id_json(wanted),"reason":reason}));
            return Ok((device, true));
        }

        tokio::time::sleep(Duration::from_millis(20)).await;
    }
}

async fn run(key: [u8; 8]) -> Result<(), String> {
    let (commands_tx, mut commands_rx) = mpsc::unbounded_channel();
    input_thread(commands_tx);

    let mut device = AntDevice::open().map_err(|e| describe_ant_usb_error(&e.to_string()).1)?;
    device.reset().await.map_err(|e| format!("ANT USB reset: {e}"))?;
    let mut found: HashMap<DeviceId, DiscoveredDevice> = HashMap::new();

    loop {
        let config = DiscoveryConfig {
            device_types: vec![DeviceType::HeartRate, DeviceType::BikePower, DeviceType::FitnessEquipment],
            ..DiscoveryConfig::new(key)
        };
        let mut discovery = Discovery::new(device, config);
        discovery.start().await.map_err(|e| format!("ANT+ scan start: {e}"))?;
        emit(json!({"type":"status","text":"ANT+ scan running"}));
        log_line(LogLevel::Info, "INFO", "ANT+ discovery started");

        let next_device = loop {
            match commands_rx.try_recv() {
                Ok(command) => match command["command"].as_str().unwrap_or("") {
                    "stop" => {
                        let _ = discovery.stop().await;
                        return Ok(());
                    }
                    "connect" => {
                        let wanted = DeviceId {
                            device_number: command["deviceNumber"].as_u64().unwrap_or(0) as u16,
                            device_type: command["deviceType"].as_u64().unwrap_or(0) as u8,
                            transmission_type: command["transmissionType"].as_u64().unwrap_or(0) as u8,
                        };
                        if let Some(selected) = found.get(&wanted).cloned() {
                            log_line(LogLevel::Info, "INFO", &format!("Pairing ANT+ device {wanted}"));
                            match Session::from_discovery(discovery, vec![selected]).await {
                                Ok(session) => {
                                    let (returned_device, keep_running) = run_session(session, wanted, &mut commands_rx).await?;
                                    if !keep_running {
                                        return Ok(());
                                    }
                                    break returned_device;
                                }
                                Err(e) => {
                                    let msg = format!("ANT+ pairing: {e}");
                                    log_line(LogLevel::Warn, "WARN", &msg);
                                    emit(json!({"type":"error","text":msg}));
                                    let mut reopened = AntDevice::open().map_err(|err| format!("USB dongle: {err}"))?;
                                    reopened.reset().await.map_err(|err| format!("ANT USB reset: {err}"))?;
                                    break reopened;
                                }
                            }
                        } else {
                            let msg = "Selected ANT+ device is no longer available";
                            log_line(LogLevel::Warn, "WARN", msg);
                            emit(json!({"type":"error","text":msg}));
                        }
                    }
                    _ => {}
                },
                Err(mpsc::error::TryRecvError::Disconnected) => {
                    let _ = discovery.stop().await;
                    return Ok(());
                }
                Err(mpsc::error::TryRecvError::Empty) => {}
            }

            if let Some(event) = discovery.poll().await {
                if let DiscoveryEvent::DeviceFound(dev) | DiscoveryEvent::DeviceUpdated(dev) = event {
                    let id = dev.id;
                    let is_new = !found.contains_key(&id);
                    found.insert(id, dev.clone());
                    if is_new {
                        log_line(
                            LogLevel::Info,
                            "INFO",
                            &format!("Discovered ANT+ {} ({})", dev.display_name(), dev.device_type.name()),
                        );
                    }
                    emit(json!({
                        "type":"device",
                        "id":id_json(id),
                        "name":dev.display_name(),
                        "profile":dev.device_type.name()
                    }));
                }
            }
            tokio::time::sleep(Duration::from_millis(20)).await;
        };

        device = next_device;
        device.reset().await.map_err(|e| format!("ANT USB reset: {e}"))?;
    }
}

#[tokio::main]
async fn main() {
    let args: Vec<String> = std::env::args().collect();
    let mut cli_level: Option<String> = None;
    for i in 0..args.len() {
        if let Some(val) = args[i].strip_prefix("--log-level=").or_else(|| args[i].strip_prefix("--loglevel=")) {
            cli_level = Some(val.to_string());
        } else if (args[i] == "--log-level" || args[i] == "--loglevel") && i + 1 < args.len() {
            cli_level = Some(args[i + 1].clone());
        }
    }
    let resolved_level = cli_level
        .or_else(|| std::env::var("KINETIQO_LOG_LEVEL").ok())
        .unwrap_or_else(|| "DEBUG".to_string());
    MIN_LOG_LEVEL.store(parse_log_level(&resolved_level) as u8, Ordering::Relaxed);

    if args.iter().any(|a| a == "--self-test") {
        for valid in ["0000000000000000", "A1B2C3D4E5F60718"] {
            assert!(parse_key(valid).is_ok());
        }
        for invalid in ["", "1234", "GG00000000000000"] {
            assert!(parse_key(invalid).is_err());
        }
        println!("ANT+ bridge self-test passed");
        return;
    }
    if args.iter().any(|a| a == "--list-adapters") {
        let adapters = list_ant_adapters();
        println!("{}", json!({"adapters": adapters}));
        return;
    }
    if args.iter().any(|a| a == "--check-usb") {
        match AntDevice::open() {
            Ok(_) => {
                println!("ANT+ USB dongle available");
                return;
            }
            Err(error) => {
                let (code, detail) = describe_ant_usb_error(&error.to_string());
                eprintln!("{detail}");
                std::process::exit(code);
            }
        }
    }
    let key_arg = std::env::var("KINETIQO_ANTPLUS_NETWORK_KEY").unwrap_or_default();
    let key = match parse_key(&key_arg) {
        Ok(key) => key,
        Err(error) => { emit(json!({"type":"error","text":error})); std::process::exit(2); }
    };
    if let Err(error) = run(key).await {
        log_line(LogLevel::Error, "ERROR", &error);
        emit(json!({"type":"error","text":error}));
        std::process::exit(1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test] fn parses_hex_key() {
        assert_eq!(parse_key("A1B2C3D4E5F60718").unwrap(), [0xA1,0xB2,0xC3,0xD4,0xE5,0xF6,0x07,0x18]);
    }
    #[test] fn accepts_separators() { assert!(parse_key("A1:B2:C3:D4:E5:F6:07:18").is_ok()); }
    #[test] fn rejects_wrong_length() { assert!(parse_key("A1B2").is_err()); }
    #[test] fn rejects_non_hex() { assert!(parse_key("A1B2C3D4E5F6071Z").is_err()); }
    #[test] fn parses_log_levels() {
        assert!(parse_log_level("debug") == LogLevel::Debug);
        assert!(parse_log_level("INFO") == LogLevel::Info);
        assert!(parse_log_level("warning") == LogLevel::Warn);
        assert!(parse_log_level("error") == LogLevel::Error);
        assert!(parse_log_level("off") == LogLevel::Off);
    }
    #[test] fn maps_power_meter_telemetry() {
        let data = DeviceData::Power(antplus::PowerData {
            instantaneous_power: 245,
            cadence: Some(91),
            ..Default::default()
        });
        let value = telemetry_json(data);
        assert_eq!(value["power"], 245);
        assert_eq!(value["cadence"], 91);
        assert!(value["heartRate"].is_null());
    }
    #[test] fn maps_heart_rate_telemetry() {
        let data = DeviceData::HeartRate(antplus::HeartRateData {
            heart_rate: 142,
            ..Default::default()
        });
        let value = telemetry_json(data);
        assert_eq!(value["heartRate"], 142);
        assert!(value["power"].is_null());
    }
    #[test] fn maps_fe_trainer_telemetry() {
        let data = DeviceData::FitnessEquipment(antplus::FitnessEquipmentData {
            instantaneous_power: Some(210),
            cadence: Some(86),
            heart_rate: Some(138),
            ..Default::default()
        });
        let value = telemetry_json(data);
        assert_eq!(value["power"], 210);
        assert_eq!(value["cadence"], 86);
        assert_eq!(value["heartRate"], 138);
    }
}
