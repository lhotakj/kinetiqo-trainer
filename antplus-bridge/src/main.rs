mod usb_transport;

use antplus::{
    AntError, AntMessage, DeviceData, DeviceId, DeviceType, Manufacturer, MessageId, ProductInfo,
    ResponseCode,
    channel::{ANT_PLUS_RF_FREQUENCY, ChannelType},
    data as ant_data,
    discovery::common_page,
};
use serde_json::{Value, json};
use std::{
    collections::{HashMap, VecDeque},
    io::{self, BufRead, Write},
    sync::atomic::{AtomicU8, Ordering},
    thread,
    time::{Duration, Instant},
};
use tokio::sync::mpsc;
use usb_transport::{AntDeviceIo, describe_ant_usb_error, list_ant_adapters};

const DEFAULT_ANTPLUS_NETWORK_KEY: [u8; 8] = [0xB9, 0xA5, 0x21, 0xFB, 0xBD, 0x72, 0xC3, 0x45];
const INITIAL_TELEMETRY_TIMEOUT: Duration = Duration::from_secs(15);
const DATA_STALE_TIMEOUT: Duration = Duration::from_secs(8);
const SEARCH_DEVICE_TYPES: [DeviceType; 5] = [
    DeviceType::HeartRate,
    DeviceType::BikePower,
    DeviceType::FitnessEquipment,
    DeviceType::BikeSpeedCadence,
    DeviceType::BikeCadence,
];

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
    let compact: String = value
        .chars()
        .filter(|c| !c.is_ascii_whitespace() && *c != ':' && *c != '-')
        .collect();
    if compact.len() != 16 {
        return Err("ANT+ network key must contain exactly 16 hexadecimal characters".into());
    }
    let mut key = [0u8; 8];
    for (i, byte) in key.iter_mut().enumerate() {
        *byte = u8::from_str_radix(&compact[i * 2..i * 2 + 2], 16)
            .map_err(|_| "ANT+ network key contains a non-hexadecimal character".to_string())?;
    }
    Ok(key)
}

fn id_json(id: DeviceId) -> Value {
    json!({
        "deviceNumber": id.device_number,
        "deviceType": id.device_type,
        "transmissionType": id.transmission_type
    })
}

fn fec_target_power_payload(watts: u16) -> [u8; 8] {
    let quarter_watts = watts.min(4000).saturating_mul(4);
    [
        0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        (quarter_watts & 0xFF) as u8,
        (quarter_watts >> 8) as u8,
    ]
}

fn fec_track_resistance_payload(grade_percent: f64, rolling_resistance: f64) -> [u8; 8] {
    let safe_grade = if grade_percent.is_finite() {
        grade_percent.clamp(-200.0, 200.0)
    } else {
        0.0
    };
    let raw_grade = ((safe_grade + 200.0) * 100.0).round() as u16;
    let crr = if rolling_resistance.is_finite() && (0.0..=0.0127).contains(&rolling_resistance) {
        (rolling_resistance / 0.00005).round() as u8
    } else {
        0xFF
    };
    [
        0x33, 0xFF, 0xFF, 0xFF, 0xFF,
        (raw_grade & 0xFF) as u8,
        (raw_grade >> 8) as u8,
        crr,
    ]
}

fn telemetry_json(data: DeviceData) -> Value {
    match data {
        DeviceData::Power(p) => json!({
            "power": p.instantaneous_power,
            "cadence": p.cadence,
            "heartRate": null,
            "speed": null
        }),
        DeviceData::FitnessEquipment(fe) => json!({
            "power": fe.instantaneous_power,
            "speed": fe.speed_kmh(),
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

#[derive(Default, Clone)]
struct CrankCadenceTracker {
    last_sample: Option<(u16, u16)>,
    last_change_at: Option<Instant>,
    last_rpm: u16,
}

impl CrankCadenceTracker {
    fn update(&mut self, event_time: u16, revolutions: u16) -> Option<u16> {
        let Some((prev_time, prev_rev)) = self.last_sample else {
            self.last_sample = Some((event_time, revolutions));
            self.last_change_at = Some(Instant::now());
            return None;
        };
        if revolutions != prev_rev {
            let d_rev = revolutions.wrapping_sub(prev_rev);
            let d_ticks = event_time.wrapping_sub(prev_time);
            self.last_sample = Some((event_time, revolutions));
            self.last_change_at = Some(Instant::now());
            if d_ticks > 0 && d_rev < 32 {
                let rpm = ((f64::from(d_rev) * 60.0 * 1024.0) / f64::from(d_ticks)).round();
                if (0.0..=250.0).contains(&rpm) {
                    self.last_rpm = rpm as u16;
                    return Some(self.last_rpm);
                }
            }
            return None;
        }
        if let Some(changed) = self.last_change_at {
            if changed.elapsed() >= Duration::from_secs(3) && self.last_rpm != 0 {
                self.last_rpm = 0;
                return Some(0);
            }
        }
        None
    }
}

fn parse_cadence_telemetry(
    device_type: u8,
    payload: &[u8],
    tracker: &mut CrankCadenceTracker,
) -> Option<Value> {
    if payload.len() < 8 {
        return None;
    }
    let (event_time, revolutions) = match device_type {
        121 => (
            u16::from_le_bytes([payload[0], payload[1]]),
            u16::from_le_bytes([payload[2], payload[3]]),
        ),
        122 => (
            u16::from_le_bytes([payload[4], payload[5]]),
            u16::from_le_bytes([payload[6], payload[7]]),
        ),
        _ => return None,
    };
    let rpm = tracker.update(event_time, revolutions)?;
    Some(json!({
        "power": null,
        "cadence": rpm,
        "heartRate": null
    }))
}

fn parse_extended_device_id(data: &[u8]) -> Option<DeviceId> {
    if data.len() < 13 {
        return None;
    }
    let byte9 = data[9];
    // EnableExtendedMessages (0x66) emits 13-byte legacy format ([9..13] = dev_lo, dev_hi, dev_type, trans_type).
    // LibConfig (0x6E) flag format is >=14 bytes with bit 7 (0x80) set and reserved bits 0..4 (0x1F) clear.
    let (device_number, device_type, transmission_type) =
        if data.len() >= 14 && (byte9 & 0x80) != 0 && (byte9 & 0x1F) == 0 {
            (
                u16::from_le_bytes([data[10], data[11]]),
                data[12],
                data[13],
            )
        } else {
            (
                u16::from_le_bytes([data[9], data[10]]),
                data[11],
                data[12],
            )
        };
    if device_number == 0 || device_type == 0 {
        return None;
    }
    Some(DeviceId {
        device_number,
        device_type,
        transmission_type,
    })
}

#[derive(Clone)]
struct DiscoveredInfo {
    id: DeviceId,
    device_type: DeviceType,
    product_info: ProductInfo,
    requested_info: bool,
}

impl DiscoveredInfo {
    fn display_name(&self) -> String {
        let type_name = self.device_type.name();
        let product_name = self.product_info.display_name();
        if product_name == "Unknown" {
            format!("{type_name} [{}]", self.id)
        } else {
            format!("{product_name} ({type_name})")
        }
    }

    fn update_common_page(&mut self, page: u8, payload: &[u8]) -> bool {
        if payload.len() < 8 {
            return false;
        }
        match page {
            common_page::MANUFACTURER_ID => {
                let mfr = Manufacturer(u16::from_le_bytes([payload[4], payload[5]]));
                let model = u16::from_le_bytes([payload[6], payload[7]]);
                let changed = self.product_info.manufacturer != Some(mfr)
                    || self.product_info.model_number != Some(model);
                self.product_info.hardware_revision = Some(payload[3]);
                self.product_info.manufacturer = Some(mfr);
                self.product_info.model_number = Some(model);
                changed
            }
            common_page::PRODUCT_INFO => {
                let serial = u32::from_le_bytes([payload[4], payload[5], payload[6], payload[7]]);
                let changed = self.product_info.serial_number != Some(serial);
                self.product_info.serial_number = Some(serial);
                changed
            }
            _ => false,
        }
    }
}

#[derive(Clone)]
struct PairedSlot {
    id: DeviceId,
    connected_at: Instant,
    last_data_at: Option<Instant>,
    cadence_tracker: CrankCadenceTracker,
    heart_rate_rr_tracker: HeartRateRrTracker,
}

#[derive(Default, Clone)]
struct HeartRateRrTracker {
    last_beat: Option<(u8, u16)>,
}

impl HeartRateRrTracker {
    // ANT+ HRM page 4 carries previous/current event timestamps and beat count.
    // Page 0 carries the current event timestamp/count; consecutive samples are
    // a compatible fallback. Event time is a wrapping 16-bit 1/1024 s clock.
    fn parse(&mut self, payload: &[u8]) -> Vec<f64> {
        if payload.len() < 8 { return Vec::new(); }
        let page = payload[0] & 0x7f;
        let mut result = Vec::new();
        if page == 4 {
            let previous = u16::from_le_bytes([payload[2], payload[3]]);
            let current = u16::from_le_bytes([payload[4], payload[5]]);
            let beat_count = payload[6];
            let delta_ticks = current.wrapping_sub(previous);
            let consecutive = self.last_beat.map_or(true, |(last_count, _)| beat_count.wrapping_sub(last_count) == 1);
            if consecutive && delta_ticks > 0 {
                let rr_ms = f64::from(delta_ticks) * 1000.0 / 1024.0;
                if (250.0..=2500.0).contains(&rr_ms) { result.push(rr_ms); }
            }
            self.last_beat = Some((beat_count, current));
        } else if page == 0 {
            let current = u16::from_le_bytes([payload[4], payload[5]]);
            let beat_count = payload[6];
            if let Some((last_count, last_time)) = self.last_beat {
                if beat_count.wrapping_sub(last_count) == 1 {
                    let delta_ticks = current.wrapping_sub(last_time);
                    let rr_ms = f64::from(delta_ticks) * 1000.0 / 1024.0;
                    if delta_ticks > 0 && (250.0..=2500.0).contains(&rr_ms) {
                        result.push(rr_ms);
                    }
                }
            }
            self.last_beat = Some((beat_count, current));
        }
        result
    }
}

#[derive(Clone)]
enum ChannelSlot {
    Free,
    Search(DeviceType),
    Paired(PairedSlot),
}

struct AntEngine {
    device: AntDeviceIo,
    slots: Vec<ChannelSlot>,
    backlog: VecDeque<AntMessage>,
    found: HashMap<DeviceId, DiscoveredInfo>,
    supports_ext_assign: bool,
}

impl AntEngine {
    async fn wait_response_for(
        &mut self,
        expected_channel: Option<u8>,
        timeout: Duration,
    ) -> Result<(), String> {
        let deadline = tokio::time::Instant::now() + timeout;
        while tokio::time::Instant::now() < deadline {
            match self.device.recv_timeout(Duration::from_millis(60)).await {
                Ok(msg) if msg.msg_id == MessageId::ChannelResponse && msg.data.len() >= 3 => {
                    let ch = msg.data[0];
                    let code = msg.data[2];
                    if expected_channel.is_none_or(|want| want == ch) {
                        if code == ResponseCode::NoError as u8 {
                            return Ok(());
                        }
                        if code == ResponseCode::TxComplete as u8
                            || code == ResponseCode::RxFail as u8
                        {
                            self.backlog.push_back(msg);
                            continue;
                        }
                        return Err(format!("ANT channel {ch} response error 0x{code:02X}"));
                    }
                    self.backlog.push_back(msg);
                }
                Ok(msg) => self.backlog.push_back(msg),
                Err(AntError::Timeout) => {}
                Err(e) => return Err(format!("ANT I/O error: {e}")),
            }
        }
        Err("Timed out waiting for ANT channel response".to_string())
    }

    async fn close_and_unassign_channel(&mut self, ch: u8) -> Result<(), String> {
        self.device.send(AntMessage::close_channel(ch)).await?;
        let deadline = tokio::time::Instant::now() + Duration::from_millis(800);
        while tokio::time::Instant::now() < deadline {
            match self.device.recv_timeout(Duration::from_millis(50)).await {
                Ok(msg) if msg.msg_id == MessageId::ChannelResponse && msg.data.len() >= 3 => {
                    let msg_ch = msg.data[0];
                    let code = msg.data[2];
                    if msg_ch == ch
                        && (code == ResponseCode::ChannelClosed as u8
                            || code == ResponseCode::ChannelInWrongState as u8)
                    {
                        break;
                    }
                    self.backlog.push_back(msg);
                }
                Ok(msg) => self.backlog.push_back(msg),
                Err(AntError::Timeout) => {}
                Err(e) => return Err(format!("ANT close channel error: {e}")),
            }
        }
        self.device.send(AntMessage::unassign_channel(ch)).await?;
        let _ = self.wait_response_for(Some(ch), Duration::from_millis(600)).await;
        if let Some(slot) = self.slots.get_mut(ch as usize) {
            *slot = ChannelSlot::Free;
        }
        Ok(())
    }

    async fn open_channel_common(
        &mut self,
        ch: u8,
        device_number: u16,
        device_type: u8,
        transmission_type: u8,
        period: u16,
        search_timeout: u8,
        low_priority_search_timeout: u8,
        background_scan: bool,
    ) -> Result<(), String> {
        let assign_msg = if background_scan {
            AntMessage::new(
                MessageId::AssignChannel,
                vec![ch, ChannelType::Slave as u8, 0, 0x01],
            )
        } else {
            AntMessage::assign_channel(ch, ChannelType::Slave as u8, 0)
        };
        self.device.send(assign_msg).await?;
        self.wait_response_for(Some(ch), Duration::from_secs(1))
            .await?;

        self.device
            .send(AntMessage::set_channel_id(
                ch,
                device_number,
                device_type,
                transmission_type,
            ))
            .await?;
        self.wait_response_for(Some(ch), Duration::from_secs(1))
            .await?;

        self.device
            .send(AntMessage::set_channel_period(ch, period))
            .await?;
        self.wait_response_for(Some(ch), Duration::from_secs(1))
            .await?;

        self.device
            .send(AntMessage::set_rf_frequency(ch, ANT_PLUS_RF_FREQUENCY))
            .await?;
        self.wait_response_for(Some(ch), Duration::from_secs(1))
            .await?;

        self.device
            .send(AntMessage::set_search_timeout(ch, search_timeout))
            .await?;
        self.wait_response_for(Some(ch), Duration::from_secs(1))
            .await?;

        self.device
            .send(AntMessage::new(
                MessageId::SetLowPrioritySearchTimeout,
                vec![ch, low_priority_search_timeout],
            ))
            .await?;
        self.wait_response_for(Some(ch), Duration::from_secs(1))
            .await?;

        self.device.send(AntMessage::open_channel(ch)).await?;
        self.wait_response_for(Some(ch), Duration::from_secs(1))
            .await?;
        Ok(())
    }

    async fn ensure_search_channels(&mut self) -> Result<(), String> {
        for dt in SEARCH_DEVICE_TYPES {
            let already_searching = self
                .slots
                .iter()
                .any(|s| matches!(s, ChannelSlot::Search(existing) if *existing == dt));
            if already_searching {
                continue;
            }
            let Some(free_ch) = self
                .slots
                .iter()
                .position(|s| matches!(s, ChannelSlot::Free))
            else {
                break;
            };
            let ch = free_ch as u8;
            // Background scanning (ext_assign=0x01) + low-priority 0xFF keeps wildcard discovery
            // running indefinitely across multiple sensors without locking onto one device or
            // starving paired channels.
            self.open_channel_common(
                ch,
                0,
                dt.as_u8(),
                0,
                dt.period(),
                0,
                0xFF,
                self.supports_ext_assign,
            )
            .await?;
            self.slots[free_ch] = ChannelSlot::Search(dt);
        }
        Ok(())
    }

    async fn pair_device(&mut self, wanted: DeviceId) -> Result<(), String> {
        if wanted.device_number == 0 || wanted.device_type == 0 {
            return Err("Invalid ANT+ device ID".to_string());
        }
        if self
            .slots
            .iter()
            .any(|s| matches!(s, ChannelSlot::Paired(p) if p.id == wanted))
        {
            emit(json!({
                "type": "status",
                "text": "Pairing ANT+ sensor…",
                "id": id_json(wanted)
            }));
            return Ok(());
        }

        let target_dt = DeviceType::from_u8(wanted.device_type);
        // When background scanning (ext_assign=0x01) is unavailable, a wildcard search channel
        // locks onto the first seen device and would block a separate paired channel for the same
        // sensor; close the search channel for this device type first in that fallback mode.
        if !self.supports_ext_assign {
            if let Some(same_search) = self
                .slots
                .iter()
                .position(|s| matches!(s, ChannelSlot::Search(dt) if *dt == target_dt))
            {
                self.close_and_unassign_channel(same_search as u8).await?;
            }
        }

        let ch_idx = if let Some(free_idx) = self
            .slots
            .iter()
            .position(|s| matches!(s, ChannelSlot::Free))
        {
            free_idx
        } else if let Some(same_search) = self
            .slots
            .iter()
            .position(|s| matches!(s, ChannelSlot::Search(dt) if *dt == target_dt))
        {
            self.close_and_unassign_channel(same_search as u8).await?;
            same_search
        } else if let Some(any_search) = self
            .slots
            .iter()
            .position(|s| matches!(s, ChannelSlot::Search(_)))
        {
            self.close_and_unassign_channel(any_search as u8).await?;
            any_search
        } else {
            return Err("All ANT+ hardware channels are occupied".to_string());
        };

        let ch = ch_idx as u8;
        if let Err(err) = self
            .open_channel_common(
                ch,
                wanted.device_number,
                wanted.device_type,
                wanted.transmission_type,
                target_dt.period(),
                30,
                0,
                false,
            )
            .await
        {
            let _ = self.close_and_unassign_channel(ch).await;
            let _ = self.ensure_search_channels().await;
            return Err(err);
        }

        self.slots[ch_idx] = ChannelSlot::Paired(PairedSlot {
            id: wanted,
            connected_at: Instant::now(),
            last_data_at: None,
            cadence_tracker: CrankCadenceTracker::default(),
            heart_rate_rr_tracker: HeartRateRrTracker::default(),
        });
        log_line(
            LogLevel::Info,
            "INFO",
            &format!("Paired ANT+ device {wanted} on channel {ch}"),
        );
        emit(json!({
            "type": "status",
            "text": "Pairing ANT+ sensor…",
            "id": id_json(wanted)
        }));
        Ok(())
    }

    async fn set_target_power(&mut self, watts: u16) -> Result<usize, String> {
        let channels: Vec<u8> = self.slots.iter().enumerate().filter_map(|(idx, slot)| {
            match slot {
                ChannelSlot::Paired(p)
                    if p.id.device_type == DeviceType::FitnessEquipment.as_u8() => Some(idx as u8),
                _ => None,
            }
        }).collect();
        if channels.is_empty() {
            return Err("No paired ANT+ FE-C fitness equipment is connected".to_string());
        }
        let payload = fec_target_power_payload(watts);
        for channel in &channels {
            let mut message = Vec::with_capacity(9);
            message.push(*channel);
            message.extend_from_slice(&payload);
            self.device.send(AntMessage::new(MessageId::AcknowledgedData, message)).await
                .map_err(|e| format!("Failed to send ANT+ FE-C target power: {e}"))?;
        }
        log_line(LogLevel::Info, "INFO",
                 &format!("Sent ANT+ FE-C target power {watts} W to {} trainer channel(s)", channels.len()));
        Ok(channels.len())
    }

    async fn set_track_resistance(&mut self, grade_percent: f64) -> Result<usize, String> {
        let channels: Vec<u8> = self.slots.iter().enumerate().filter_map(|(idx, slot)| {
            match slot {
                ChannelSlot::Paired(p)
                    if p.id.device_type == DeviceType::FitnessEquipment.as_u8() => Some(idx as u8),
                _ => None,
            }
        }).collect();
        if channels.is_empty() {
            return Err("No paired ANT+ FE-C fitness equipment is connected".to_string());
        }
        let payload = fec_track_resistance_payload(grade_percent, 0.004);
        for channel in &channels {
            let mut message = Vec::with_capacity(9);
            message.push(*channel);
            message.extend_from_slice(&payload);
            self.device.send(AntMessage::new(MessageId::AcknowledgedData, message)).await
                .map_err(|e| format!("Failed to send ANT+ FE-C track resistance: {e}"))?;
        }
        log_line(LogLevel::Info, "INFO",
                 &format!("Sent ANT+ FE-C simulated grade {grade_percent:.2}% to {} trainer channel(s)", channels.len()));
        Ok(channels.len())
    }

    async fn disconnect_device(&mut self, wanted: Option<DeviceId>, reason: &str) {
        let matching_channels: Vec<(usize, DeviceId)> = self
            .slots
            .iter()
            .enumerate()
            .filter_map(|(idx, slot)| match slot {
                ChannelSlot::Paired(p) if wanted.is_none_or(|w| w == p.id) => Some((idx, p.id)),
                _ => None,
            })
            .collect();

        for (idx, id) in matching_channels {
            let _ = self.close_and_unassign_channel(idx as u8).await;
            emit(json!({
                "type": "disconnected",
                "id": id_json(id),
                "reason": reason
            }));
        }
        let _ = self.ensure_search_channels().await;
    }

    async fn request_product_info(&mut self, channel: u8, page: u8) {
        let mut msg_data = Vec::with_capacity(9);
        msg_data.push(channel);
        msg_data.extend_from_slice(&[
            common_page::REQUEST_DATA_PAGE,
            0xFF,
            0xFF,
            0xFF,
            0xFF,
            0x01,
            page,
            0x01,
        ]);
        let _ = self
            .device
            .send(AntMessage::new(MessageId::AcknowledgedData, msg_data))
            .await;
    }

    async fn handle_ant_message(&mut self, msg: AntMessage) {
        match msg.msg_id {
            MessageId::BroadcastData | MessageId::AcknowledgedData => {
                if msg.data.len() < 9 {
                    return;
                }
                let ch = msg.data[0] as usize;
                let payload = &msg.data[1..9];
                let Some(slot) = self.slots.get_mut(ch) else {
                    return;
                };
                match slot {
                    ChannelSlot::Search(_) => {
                        let Some(id) = parse_extended_device_id(&msg.data) else {
                            return;
                        };
                        let dt = DeviceType::from_u8(id.device_type);
                        let page = payload[0];
                        let (should_emit, should_request_info, display_name, profile) = {
                            let entry = self.found.entry(id).or_insert_with(|| DiscoveredInfo {
                                id,
                                device_type: dt,
                                product_info: ProductInfo::default(),
                                requested_info: false,
                            });
                            let is_new = !entry.requested_info;
                            let info_changed = entry.update_common_page(page, payload);
                            let req = if !entry.requested_info {
                                entry.requested_info = true;
                                true
                            } else {
                                false
                            };
                            (is_new || info_changed, req, entry.display_name(), entry.device_type.name())
                        };
                        if should_request_info && !self.supports_ext_assign {
                            self.request_product_info(ch as u8, common_page::MANUFACTURER_ID)
                                .await;
                            self.request_product_info(ch as u8, common_page::PRODUCT_INFO)
                                .await;
                        }
                        if should_emit {
                            log_line(
                                LogLevel::Info,
                                "INFO",
                                &format!("Discovered ANT+ {display_name} ({profile})"),
                            );
                            emit(json!({
                                "type": "device",
                                "id": id_json(id),
                                "name": display_name,
                                "profile": profile
                            }));
                        }
                    }
                    ChannelSlot::Paired(paired) => {
                        let mut telemetry = if let Some(parsed) =
                            ant_data::parse_device_data(paired.id.device_type, payload)
                        {
                            Some(telemetry_json(parsed))
                        } else {
                            parse_cadence_telemetry(
                                paired.id.device_type,
                                payload,
                                &mut paired.cadence_tracker,
                            )
                        };
                        if paired.id.device_type == DeviceType::HeartRate.as_u8() {
                            let rr_intervals = paired.heart_rate_rr_tracker.parse(payload);
                            if !rr_intervals.is_empty() {
                                if let Some(ref mut data) = telemetry {
                                    data["rrIntervalsMs"] = json!(rr_intervals);
                                } else {
                                    telemetry = Some(json!({
                                        "power": null, "cadence": null, "heartRate": null,
                                        "rrIntervalsMs": rr_intervals
                                    }));
                                }
                            }
                        }
                        if paired.last_data_at.is_none() {
                            log_line(
                                LogLevel::Info,
                                "INFO",
                                &format!("First ANT+ telemetry received from {}", paired.id),
                            );
                        }
                        paired.last_data_at = Some(Instant::now());
                        if let Some(data_val) = telemetry {
                            emit(json!({
                                "type": "telemetry",
                                "id": id_json(paired.id),
                                "data": data_val
                            }));
                        }
                    }
                    ChannelSlot::Free => {}
                }
            }
            MessageId::ChannelResponse if msg.data.len() >= 3 => {
                let ch = msg.data[0] as usize;
                let code = msg.data[2];
                if code == ResponseCode::RxSearchTimeout as u8 {
                    match self.slots.get(ch).cloned() {
                        Some(ChannelSlot::Paired(paired)) => {
                            log_line(
                                LogLevel::Warn,
                                "WARN",
                                &format!("ANT+ search timeout disconnect for {}", paired.id),
                            );
                            let _ = self.close_and_unassign_channel(ch as u8).await;
                            emit(json!({
                                "type": "disconnected",
                                "id": id_json(paired.id),
                                "reason": "ANT+ search timeout"
                            }));
                            let _ = self.ensure_search_channels().await;
                        }
                        Some(ChannelSlot::Search(dt)) => {
                            log_line(
                                LogLevel::Debug,
                                "DEBUG",
                                &format!("Reopening ANT+ search channel {ch} ({dt:?}) after timeout"),
                            );
                            let _ = self.close_and_unassign_channel(ch as u8).await;
                            let _ = self.ensure_search_channels().await;
                        }
                        _ => {}
                    }
                }
            }
            _ => {}
        }
    }

    async fn check_timeouts(&mut self) {
        let mut timed_out: Vec<(DeviceId, &'static str)> = Vec::new();
        for slot in &self.slots {
            if let ChannelSlot::Paired(p) = slot {
                match p.last_data_at {
                    Some(last) if last.elapsed() >= DATA_STALE_TIMEOUT => {
                        timed_out.push((p.id, "ANT+ telemetry lost (no packets for 8s)"));
                    }
                    None if p.connected_at.elapsed() >= INITIAL_TELEMETRY_TIMEOUT => {
                        timed_out.push((p.id, "ANT+ sensor did not send telemetry within 15s"));
                    }
                    _ => {}
                }
            }
        }
        for (id, reason) in timed_out {
            log_line(LogLevel::Warn, "WARN", &format!("{reason} for {id}"));
            self.disconnect_device(Some(id), reason).await;
        }
    }

    async fn shutdown(&mut self) {
        let active_channels: Vec<u8> = self
            .slots
            .iter()
            .enumerate()
            .filter_map(|(idx, s)| match s {
                ChannelSlot::Free => None,
                _ => Some(idx as u8),
            })
            .collect();
        for ch in active_channels {
            let _ = self.close_and_unassign_channel(ch).await;
        }
        let _ = self
            .device
            .send(AntMessage::enable_extended_messages(false))
            .await;
    }
}

fn input_thread(tx: mpsc::UnboundedSender<Value>) {
    thread::spawn(move || {
        for line in io::stdin().lock().lines() {
            match line {
                Ok(line) => {
                    if let Ok(value) = serde_json::from_str::<Value>(&line) {
                        if tx.send(value).is_err() {
                            break;
                        }
                    }
                }
                Err(_) => break,
            }
        }
    });
}

async fn run(key: [u8; 8], preferred_adapter: Option<String>) -> Result<(), String> {
    let (commands_tx, mut commands_rx) = mpsc::unbounded_channel();
    input_thread(commands_tx);

    let mut device = AntDeviceIo::open(preferred_adapter.as_deref())
        .map_err(|e| describe_ant_usb_error(&e).1)?;
    let adapter_label = device.adapter_label().to_string();
    device.reset().await?;
    let (max_channels, supports_ext_assign) = device.query_capabilities().await;
    let max_channels = max_channels as usize;

    let mut engine = AntEngine {
        device,
        slots: vec![ChannelSlot::Free; max_channels],
        backlog: VecDeque::new(),
        found: HashMap::new(),
        supports_ext_assign,
    };

    engine
        .device
        .send(AntMessage::enable_extended_messages(true))
        .await?;
    engine.wait_response_for(None, Duration::from_secs(1)).await?;

    engine
        .device
        .send(AntMessage::set_network_key(0, key))
        .await?;
    engine.wait_response_for(None, Duration::from_secs(1)).await?;

    engine.ensure_search_channels().await?;
    emit(json!({"type": "adapter", "target": adapter_label}));
    emit(json!({"type": "status", "text": "ANT+ scan running"}));
    log_line(
        LogLevel::Info,
        "INFO",
        &format!("ANT+ multi-channel engine started on {adapter_label} ({max_channels} channels)"),
    );

    loop {
        loop {
            match commands_rx.try_recv() {
                Ok(command) => match command["command"].as_str().unwrap_or("") {
                    "stop" => {
                        engine.shutdown().await;
                        return Ok(());
                    }
                    "connect" => {
                        let wanted = DeviceId {
                            device_number: command["deviceNumber"].as_u64().unwrap_or(0) as u16,
                            device_type: command["deviceType"].as_u64().unwrap_or(0) as u8,
                            transmission_type: command["transmissionType"].as_u64().unwrap_or(0) as u8,
                        };
                        log_line(LogLevel::Info, "INFO", &format!("Pairing ANT+ device {wanted}"));
                        if let Err(err) = engine.pair_device(wanted).await {
                            let msg = format!("ANT+ pairing: {err}");
                            log_line(LogLevel::Warn, "WARN", &msg);
                            emit(json!({"type": "error", "text": msg, "id": id_json(wanted)}));
                        }
                    }
                    "setTargetPower" => {
                        let watts = command["watts"].as_u64().unwrap_or(0).min(4000) as u16;
                        if let Err(err) = engine.set_target_power(watts).await {
                            log_line(LogLevel::Warn, "WARN", &err);
                            emit(json!({"type": "error", "text": err}));
                        }
                    },
                    "setTrackResistance" => {
                        let grade = command["gradePercent"].as_f64().unwrap_or(0.0);
                        if !grade.is_finite() || !(-20.0..=25.0).contains(&grade) {
                            let err = "ANT+ FE-C simulated grade must be between -20% and +25%".to_string();
                            log_line(LogLevel::Warn, "WARN", &err);
                            emit(json!({"type": "error", "text": err}));
                        } else if let Err(err) = engine.set_track_resistance(grade).await {
                            log_line(LogLevel::Warn, "WARN", &err);
                            emit(json!({"type": "error", "text": err}));
                        }
                    }
                    "disconnect" => {
                        let wanted = command
                            .get("deviceNumber")
                            .and_then(|v| v.as_u64())
                            .map(|num| DeviceId {
                                device_number: num as u16,
                                device_type: command["deviceType"].as_u64().unwrap_or(0) as u8,
                                transmission_type: command["transmissionType"].as_u64().unwrap_or(0) as u8,
                            });
                        engine.disconnect_device(wanted, "Disconnected by user").await;
                    }
                    _ => {}
                },
                Err(mpsc::error::TryRecvError::Disconnected) => {
                    engine.shutdown().await;
                    return Ok(());
                }
                Err(mpsc::error::TryRecvError::Empty) => break,
            }
        }

        while let Some(msg) = engine.backlog.pop_front() {
            engine.handle_ant_message(msg).await;
        }

        match engine.device.recv_timeout(Duration::from_millis(20)).await {
            Ok(msg) => engine.handle_ant_message(msg).await,
            Err(AntError::Timeout) => {}
            Err(AntError::Disconnected) => {
                return Err("USB dongle disconnected".to_string());
            }
            Err(e) => {
                log_line(LogLevel::Warn, "WARN", &format!("ANT+ message read error: {e}"));
            }
        }

        engine.check_timeouts().await;
    }
}

#[tokio::main]
async fn main() {
    let args: Vec<String> = std::env::args().collect();
    let mut cli_level: Option<String> = None;
    let mut cli_adapter: Option<String> = None;
    for i in 0..args.len() {
        if let Some(val) = args[i]
            .strip_prefix("--log-level=")
            .or_else(|| args[i].strip_prefix("--loglevel="))
        {
            cli_level = Some(val.to_string());
        } else if (args[i] == "--log-level" || args[i] == "--loglevel") && i + 1 < args.len() {
            cli_level = Some(args[i + 1].clone());
        } else if let Some(val) = args[i].strip_prefix("--adapter=") {
            cli_adapter = Some(val.to_string());
        } else if args[i] == "--adapter" && i + 1 < args.len() {
            cli_adapter = Some(args[i + 1].clone());
        }
    }
    let resolved_level = cli_level
        .or_else(|| std::env::var("KINETIQO_LOG_LEVEL").ok())
        .unwrap_or_else(|| "DEBUG".to_string());
    MIN_LOG_LEVEL.store(parse_log_level(&resolved_level) as u8, Ordering::Relaxed);
    let preferred_adapter = cli_adapter.or_else(|| {
        std::env::var("KINETIQO_ANTPLUS_ADAPTER")
            .ok()
            .filter(|s| !s.trim().is_empty())
    });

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
        let adapters: Vec<Value> = list_ant_adapters().into_iter().map(|a| a.to_json()).collect();
        println!("{}", json!({"adapters": adapters}));
        return;
    }
    if args.iter().any(|a| a == "--check-usb") {
        match AntDeviceIo::open(preferred_adapter.as_deref()) {
            Ok(dev) => {
                println!("ANT+ USB dongle available ({})", dev.adapter_label());
                return;
            }
            Err(error) => {
                let (code, detail) = describe_ant_usb_error(&error);
                eprintln!("{detail}");
                std::process::exit(code);
            }
        }
    }
    let key_arg = std::env::var("KINETIQO_ANTPLUS_NETWORK_KEY").unwrap_or_default();
    let key = if key_arg.trim().is_empty() {
        log_line(
            LogLevel::Info,
            "INFO",
            "Using built-in ANT+ network key (override with KINETIQO_ANTPLUS_NETWORK_KEY if needed)",
        );
        DEFAULT_ANTPLUS_NETWORK_KEY
    } else {
        match parse_key(&key_arg) {
            Ok(key) => key,
            Err(error) => {
                emit(json!({"type": "error", "text": error}));
                std::process::exit(2);
            }
        }
    };
    if let Err(error) = run(key, preferred_adapter).await {
        log_line(LogLevel::Error, "ERROR", &error);
        emit(json!({"type": "error", "text": error}));
        std::process::exit(1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn builds_fec_target_power_page_49_in_quarter_watts() {
        assert_eq!(fec_target_power_payload(250), [0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xE8, 0x03]);
        assert_eq!(fec_target_power_payload(4000), [0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x80, 0x3E]);
        assert_eq!(fec_target_power_payload(5000), [0x31, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x80, 0x3E]);
    }

    #[test]
    fn parses_hex_key() {
        assert_eq!(
            parse_key("A1B2C3D4E5F60718").unwrap(),
            [0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6, 0x07, 0x18]
        );
    }
    #[test]
    fn accepts_separators() {
        assert!(parse_key("A1:B2:C3:D4:E5:F6:07:18").is_ok());
    }
    #[test]
    fn rejects_wrong_length() {
        assert!(parse_key("A1B2").is_err());
    }
    #[test]
    fn rejects_non_hex() {
        assert!(parse_key("A1B2C3D4E5F6071Z").is_err());
    }
    #[test]
    fn parses_log_levels() {
        assert!(parse_log_level("debug") == LogLevel::Debug);
        assert!(parse_log_level("INFO") == LogLevel::Info);
        assert!(parse_log_level("warning") == LogLevel::Warn);
        assert!(parse_log_level("error") == LogLevel::Error);
        assert!(parse_log_level("off") == LogLevel::Off);
    }
    #[test]
    fn maps_power_meter_telemetry() {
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
    #[test]
    fn maps_heart_rate_telemetry() {
        let data = DeviceData::HeartRate(antplus::HeartRateData {
            heart_rate: 142,
            ..Default::default()
        });
        let value = telemetry_json(data);
        assert_eq!(value["heartRate"], 142);
        assert!(value["power"].is_null());
    }
    #[test]
    fn maps_fe_trainer_telemetry() {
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
    #[test]
    fn parses_extended_flag_and_legacy_ids() {
        // Flag format: byte9 has 0x80 set
        let flag_pkt = [0, 1, 2, 3, 4, 5, 6, 7, 8, 0x80, 0x39, 0x30, 120, 0x01];
        let id = parse_extended_device_id(&flag_pkt).unwrap();
        assert_eq!(id.device_number, 12345);
        assert_eq!(id.device_type, 120);
        assert_eq!(id.transmission_type, 1);

        // Legacy format
        let legacy_pkt = [0, 1, 2, 3, 4, 5, 6, 7, 8, 0x39, 0x30, 11, 0x05];
        let id2 = parse_extended_device_id(&legacy_pkt).unwrap();
        assert_eq!(id2.device_number, 12345);
        assert_eq!(id2.device_type, 11);
        assert_eq!(id2.transmission_type, 5);

        // Legacy format where low byte of device_number has bit 7 set (e.g., 49813 = 0xC295)
        let legacy_bit7_pkt = [0, 1, 2, 3, 4, 5, 6, 7, 8, 0x95, 0xC2, 11, 0x05];
        let id3 = parse_extended_device_id(&legacy_bit7_pkt).unwrap();
        assert_eq!(id3.device_number, 49813);
        assert_eq!(id3.device_type, 11);
        assert_eq!(id3.transmission_type, 5);
    }
    #[test]
    fn parses_ant_plus_hrm_page4_rr_intervals_and_rollover() {
        let mut tracker = HeartRateRrTracker::default();
        let first = [0x04, 0xff, 0x00, 0x04, 0x00, 0x08, 0x2a, 0x64];
        assert_eq!(tracker.parse(&first), vec![1000.0]);
        let next = [0x04, 0xff, 0x00, 0x08, 0x00, 0x0c, 0x2b, 0x64];
        assert_eq!(tracker.parse(&next), vec![1000.0]);

        let mut rollover = HeartRateRrTracker::default();
        let before = [0x04, 0xff, 0x00, 0xfc, 0x00, 0x00, 0x10, 0x64];
        let after = [0x04, 0xff, 0x00, 0x00, 0x00, 0x04, 0x11, 0x64];
        assert_eq!(rollover.parse(&before), vec![1000.0]);
        assert_eq!(rollover.parse(&after), vec![1000.0]);
    }

    #[test]
    fn encodes_fec_track_resistance_grade_and_rolling_resistance() {
        assert_eq!(fec_track_resistance_payload(0.0, 0.004), [0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x20, 0x4E, 80]);
        assert_eq!(fec_track_resistance_payload(5.0, 0.004), [0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x14, 0x50, 80]);
        assert_eq!(fec_track_resistance_payload(-5.0, 0.004), [0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x2C, 0x4C, 80]);
        assert_eq!(&fec_track_resistance_payload(999.0, 0.004)[5..7], &[0x9C, 0x40]);
    }

    #[test]
    fn derives_ant_plus_hrm_rr_from_consecutive_page0_samples() {
        let mut tracker = HeartRateRrTracker::default();
        let first = [0x00, 0xff, 0xff, 0xff, 0x00, 0x04, 0x20, 0x64];
        let second = [0x00, 0xff, 0xff, 0xff, 0x00, 0x08, 0x21, 0x64];
        assert!(tracker.parse(&first).is_empty());
        assert_eq!(tracker.parse(&second), vec![1000.0]);
        let skipped = [0x00, 0xff, 0xff, 0xff, 0x00, 0x0c, 0x23, 0x64];
        assert!(tracker.parse(&skipped).is_empty());
    }

    #[test]
    fn computes_cadence_from_bike_cadence_pages() {
        let mut tracker = CrankCadenceTracker::default();
        // Initial sample: time=0, rev=10
        assert!(parse_cadence_telemetry(122, &[0, 0, 0, 0, 0x00, 0x00, 10, 0], &mut tracker).is_none());
        // 1 rev in 1024 ticks (1.0s) => 60 RPM
        let val = parse_cadence_telemetry(122, &[0, 0, 0, 0, 0x00, 0x04, 11, 0], &mut tracker).unwrap();
        assert_eq!(val["cadence"], 60);
    }
}
