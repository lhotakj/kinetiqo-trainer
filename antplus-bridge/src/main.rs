use antplus::{
    AntDevice, DeviceData, DeviceId, DeviceType, DiscoveredDevice, Discovery, DiscoveryConfig,
    DiscoveryEvent, Session, SessionEvent,
};
use serde_json::{Value, json};
use std::{collections::HashMap, io::{self, BufRead, Write}, thread, time::Duration};
use tokio::sync::mpsc;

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

async fn run(key: [u8; 8]) -> Result<(), String> {
    let (commands_tx, mut commands_rx) = mpsc::unbounded_channel();
    input_thread(commands_tx);

    let mut device = AntDevice::open().map_err(|e| format!("USB dongle: {e}"))?;
    device.reset().await.map_err(|e| format!("ANT USB reset: {e}"))?;
    let config = DiscoveryConfig {
        device_types: vec![DeviceType::HeartRate, DeviceType::BikePower, DeviceType::FitnessEquipment],
        ..DiscoveryConfig::new(key)
    };
    let mut discovery = Discovery::new(device, config);
    discovery.start().await.map_err(|e| format!("ANT+ scan start: {e}"))?;
    emit(json!({"type":"status","text":"ANT+ scan running"}));

    let mut found: HashMap<DeviceId, DiscoveredDevice> = HashMap::new();
    loop {
        if let Ok(command) = commands_rx.try_recv() {
            match command["command"].as_str().unwrap_or("") {
                "stop" => { let _ = discovery.stop().await; return Ok(()); }
                "connect" => {
                    let wanted = DeviceId {
                        device_number: command["deviceNumber"].as_u64().unwrap_or(0) as u16,
                        device_type: command["deviceType"].as_u64().unwrap_or(0) as u8,
                        transmission_type: command["transmissionType"].as_u64().unwrap_or(0) as u8,
                    };
                    let selected = found.get(&wanted).cloned().ok_or("Selected ANT+ device is no longer available")?;
                    let mut session = Session::from_discovery(discovery, vec![selected]).await
                        .map_err(|e| format!("ANT+ pairing: {e}"))?;
                    emit(json!({"type":"status","text":"ANT+ sensor connected"}));
                    loop {
                        if let Ok(command) = commands_rx.try_recv() {
                            if command["command"] == "stop" { return Ok(()); }
                        }
                        if let Some(event) = session.poll().await {
                            if let SessionEvent::DataReceived { data, .. } = event {
                                emit(json!({"type":"telemetry","data":telemetry_json(data)}));
                            }
                        }
                        tokio::time::sleep(Duration::from_millis(20)).await;
                    }
                }
                _ => {}
            }
        }

        if let Some(event) = discovery.poll().await {
            if let DiscoveryEvent::DeviceFound(dev) | DiscoveryEvent::DeviceUpdated(dev) = event {
                let id = dev.id;
                found.insert(id, dev.clone());
                emit(json!({
                    "type":"device",
                    "id":id_json(id),
                    "name":dev.display_name(),
                    "profile":dev.device_type.name()
                }));
            }
        }
        tokio::time::sleep(Duration::from_millis(20)).await;
    }
}

#[tokio::main]
async fn main() {
    if std::env::args().any(|a| a == "--self-test") {
        for valid in ["0000000000000000", "A1B2C3D4E5F60718"] {
            assert!(parse_key(valid).is_ok());
        }
        for invalid in ["", "1234", "GG00000000000000"] {
            assert!(parse_key(invalid).is_err());
        }
        println!("ANT+ bridge self-test passed");
        return;
    }
    if std::env::args().any(|a| a == "--check-usb") {
        match AntDevice::open() {
            Ok(_) => {
                println!("ANT+ USB dongle available");
                return;
            }
            Err(error) => {
                eprintln!("ANT+ USB dongle unavailable: {error}");
                std::process::exit(1);
            }
        }
    }
    let key_arg = std::env::var("KINETIQO_ANTPLUS_NETWORK_KEY").unwrap_or_default();
    let key = match parse_key(&key_arg) {
        Ok(key) => key,
        Err(error) => { emit(json!({"type":"error","text":error})); std::process::exit(2); }
    };
    if let Err(error) = run(key).await {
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
