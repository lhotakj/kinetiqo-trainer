use antplus::{AntError, AntMessage, MessageId, message};
use serde_json::{Value, json};
#[cfg(target_os = "windows")]
use std::{ffi::CStr, sync::{Mutex, OnceLock}};
use std::{thread, time::Duration};
use tokio::sync::mpsc;

pub const ANT_VID: u16 = 0x0FCF;
pub const ANT_PID_USB2: u16 = 0x1008;
pub const ANT_PID_USBM: u16 = 0x1009;
const USB_TIMEOUT: Duration = Duration::from_millis(50);

#[derive(Debug, Clone)]
pub struct AdapterEntry {
    pub name: String,
    pub vid: u16,
    pub pid: u16,
    pub bus: u8,
    pub address: u8,
    pub serial: Option<String>,
    pub available: bool,
    pub status: String,
    pub backend: String,
    pub target: String,
}

impl AdapterEntry {
    pub fn to_json(&self) -> Value {
        json!({
            "name": self.name,
            "vid": format!("{:04X}", self.vid),
            "pid": format!("{:04X}", self.pid),
            "bus": self.bus,
            "address": self.address,
            "serial": self.serial,
            "available": self.available,
            "status": self.status,
            "backend": self.backend,
            "target": self.target,
        })
    }
}

fn default_stick_name(pid: u16) -> &'static str {
    match pid {
        ANT_PID_USB2 => "ANT USB Stick 2",
        ANT_PID_USBM => "ANT USB-m Stick",
        _ => "ANT+ USB Receiver",
    }
}

fn is_supported_ant_pid(pid: u16) -> bool {
    pid == ANT_PID_USB2 || pid == ANT_PID_USBM
}

trait UsbBackendHandle: Send {
    fn read_bulk(&self, buf: &mut [u8], timeout: Duration) -> Result<usize, String>;
    fn write_bulk(&self, data: &[u8], timeout: Duration) -> Result<usize, String>;
}

struct RusbBackendHandle {
    handle: rusb::DeviceHandle<rusb::GlobalContext>,
    interface: u8,
    endpoint_in: u8,
    endpoint_out: u8,
}

impl RusbBackendHandle {
    fn open_device(device: &rusb::Device<rusb::GlobalContext>) -> Result<Self, rusb::Error> {
        let handle = device.open()?;
        let config = device.active_config_descriptor()?;
        let interface = config.interfaces().next().ok_or(rusb::Error::NotFound)?;
        let iface_desc = interface.descriptors().next().ok_or(rusb::Error::NotFound)?;
        let iface_num = iface_desc.interface_number();

        let mut ep_in = 0u8;
        let mut ep_out = 0u8;
        for ep in iface_desc.endpoint_descriptors() {
            if ep.transfer_type() == rusb::TransferType::Bulk {
                match ep.direction() {
                    rusb::Direction::In => ep_in = ep.address(),
                    rusb::Direction::Out => ep_out = ep.address(),
                }
            }
        }
        if ep_in == 0 || ep_out == 0 {
            return Err(rusb::Error::NotFound);
        }

        #[cfg(target_os = "linux")]
        if let Ok(true) = handle.kernel_driver_active(iface_num) {
            let _ = handle.detach_kernel_driver(iface_num);
        }

        handle.claim_interface(iface_num)?;
        Ok(Self {
            handle,
            interface: iface_num,
            endpoint_in: ep_in,
            endpoint_out: ep_out,
        })
    }
}

impl Drop for RusbBackendHandle {
    fn drop(&mut self) {
        let _ = self.handle.release_interface(self.interface);
    }
}

impl UsbBackendHandle for RusbBackendHandle {
    fn read_bulk(&self, buf: &mut [u8], timeout: Duration) -> Result<usize, String> {
        match self.handle.read_bulk(self.endpoint_in, buf, timeout) {
            Ok(n) => Ok(n),
            Err(rusb::Error::Timeout) => Ok(0),
            Err(e) => Err(format!("USB read error: {e}")),
        }
    }

    fn write_bulk(&self, data: &[u8], timeout: Duration) -> Result<usize, String> {
        self.handle
            .write_bulk(self.endpoint_out, data, timeout)
            .map_err(|e| format!("USB write error: {e}"))
    }
}

#[cfg(target_os = "windows")]
mod win_libusb0 {
    use super::*;
    use std::ffi::{c_char, c_int, c_void};

    const LIBUSB_PATH_MAX: usize = 512;
    const LIBUSB0_ETIMEDOUT: c_int = -116;
    const USB_ENDPOINT_TYPE_MASK: u8 = 0x03;
    const USB_ENDPOINT_TYPE_BULK: u8 = 0x02;
    const USB_ENDPOINT_DIR_MASK: u8 = 0x80;

    #[repr(C, packed)]
    struct UsbBus {
        next: *mut UsbBus,
        prev: *mut UsbBus,
        dirname: [u8; LIBUSB_PATH_MAX],
        devices: *mut UsbDevice,
        location: u32,
    }

    #[repr(C, packed)]
    struct UsbDeviceDescriptor {
        b_length: u8,
        b_descriptor_type: u8,
        bcd_usb: u16,
        b_device_class: u8,
        b_device_sub_class: u8,
        b_device_protocol: u8,
        b_max_packet_size0: u8,
        id_vendor: u16,
        id_product: u16,
        bcd_device: u16,
        i_manufacturer: u8,
        i_product: u8,
        i_serial_number: u8,
        b_num_configurations: u8,
    }

    #[repr(C, packed)]
    struct UsbEndpointDescriptor {
        b_length: u8,
        b_descriptor_type: u8,
        b_endpoint_address: u8,
        bm_attributes: u8,
        w_max_packet_size: u16,
        b_interval: u8,
        b_refresh: u8,
        b_synch_address: u8,
        extra: *mut u8,
        extralen: c_int,
    }

    #[repr(C, packed)]
    struct UsbInterfaceDescriptor {
        b_length: u8,
        b_descriptor_type: u8,
        b_interface_number: u8,
        b_alternate_setting: u8,
        b_num_endpoints: u8,
        b_interface_class: u8,
        b_interface_sub_class: u8,
        b_interface_protocol: u8,
        i_interface: u8,
        endpoint: *mut UsbEndpointDescriptor,
        extra: *mut u8,
        extralen: c_int,
    }

    #[repr(C, packed)]
    struct UsbInterface {
        altsetting: *mut UsbInterfaceDescriptor,
        num_altsetting: c_int,
    }

    #[repr(C, packed)]
    struct UsbConfigDescriptor {
        b_length: u8,
        b_descriptor_type: u8,
        w_total_length: u16,
        b_num_interfaces: u8,
        b_configuration_value: u8,
        i_configuration: u8,
        bm_attributes: u8,
        max_power: u8,
        interface: *mut UsbInterface,
        extra: *mut u8,
        extralen: c_int,
    }

    #[repr(C, packed)]
    struct UsbDevice {
        next: *mut UsbDevice,
        prev: *mut UsbDevice,
        filename: [u8; LIBUSB_PATH_MAX],
        bus: *mut UsbBus,
        descriptor: UsbDeviceDescriptor,
        config: *mut UsbConfigDescriptor,
        dev: *mut c_void,
        devnum: u8,
        num_children: u8,
        children: *mut *mut UsbDevice,
    }

    type UsbInitFn = unsafe extern "C" fn();
    type UsbFindBussesFn = unsafe extern "C" fn() -> c_int;
    type UsbFindDevicesFn = unsafe extern "C" fn() -> c_int;
    type UsbGetBussesFn = unsafe extern "C" fn() -> *mut UsbBus;
    type UsbOpenFn = unsafe extern "C" fn(dev: *mut UsbDevice) -> *mut c_void;
    type UsbCloseFn = unsafe extern "C" fn(dev: *mut c_void) -> c_int;
    type UsbSetConfigurationFn = unsafe extern "C" fn(dev: *mut c_void, configuration: c_int) -> c_int;
    type UsbClaimInterfaceFn = unsafe extern "C" fn(dev: *mut c_void, interface: c_int) -> c_int;
    type UsbReleaseInterfaceFn = unsafe extern "C" fn(dev: *mut c_void, interface: c_int) -> c_int;
    type UsbBulkWriteFn = unsafe extern "C" fn(
        dev: *mut c_void,
        ep: c_int,
        bytes: *const c_char,
        size: c_int,
        timeout: c_int,
    ) -> c_int;
    type UsbBulkReadFn = unsafe extern "C" fn(
        dev: *mut c_void,
        ep: c_int,
        bytes: *mut c_char,
        size: c_int,
        timeout: c_int,
    ) -> c_int;
    type UsbGetStringSimpleFn = unsafe extern "C" fn(
        dev: *mut c_void,
        index: c_int,
        buf: *mut c_char,
        buflen: usize,
    ) -> c_int;
    type UsbStrerrorFn = unsafe extern "C" fn() -> *const c_char;

    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn LoadLibraryA(lp_lib_file_name: *const c_char) -> *mut c_void;
        fn GetProcAddress(h_module: *mut c_void, lp_proc_name: *const c_char) -> *mut c_void;
    }

    struct Libusb0Api {
        usb_init: UsbInitFn,
        usb_find_busses: UsbFindBussesFn,
        usb_find_devices: UsbFindDevicesFn,
        usb_get_busses: UsbGetBussesFn,
        usb_open: UsbOpenFn,
        usb_close: UsbCloseFn,
        usb_set_configuration: UsbSetConfigurationFn,
        usb_claim_interface: UsbClaimInterfaceFn,
        usb_release_interface: UsbReleaseInterfaceFn,
        usb_bulk_write: UsbBulkWriteFn,
        usb_bulk_read: UsbBulkReadFn,
        usb_get_string_simple: UsbGetStringSimpleFn,
        usb_strerror: UsbStrerrorFn,
    }

    unsafe impl Send for Libusb0Api {}
    unsafe impl Sync for Libusb0Api {}

    unsafe fn load_sym<T>(module: *mut c_void, name: &[u8]) -> Option<T> {
        let ptr = unsafe { GetProcAddress(module, name.as_ptr().cast()) };
        if ptr.is_null() {
            None
        } else {
            Some(unsafe { std::mem::transmute_copy(&ptr) })
        }
    }

    fn api() -> Option<&'static Libusb0Api> {
        static API: OnceLock<Option<Libusb0Api>> = OnceLock::new();
        API.get_or_init(|| unsafe {
            let module = LoadLibraryA(b"libusb0.dll\0".as_ptr().cast());
            if module.is_null() {
                return None;
            }
            let loaded = Libusb0Api {
                usb_init: load_sym(module, b"usb_init\0")?,
                usb_find_busses: load_sym(module, b"usb_find_busses\0")?,
                usb_find_devices: load_sym(module, b"usb_find_devices\0")?,
                usb_get_busses: load_sym(module, b"usb_get_busses\0")?,
                usb_open: load_sym(module, b"usb_open\0")?,
                usb_close: load_sym(module, b"usb_close\0")?,
                usb_set_configuration: load_sym(module, b"usb_set_configuration\0")?,
                usb_claim_interface: load_sym(module, b"usb_claim_interface\0")?,
                usb_release_interface: load_sym(module, b"usb_release_interface\0")?,
                usb_bulk_write: load_sym(module, b"usb_bulk_write\0")?,
                usb_bulk_read: load_sym(module, b"usb_bulk_read\0")?,
                usb_get_string_simple: load_sym(module, b"usb_get_string_simple\0")?,
                usb_strerror: load_sym(module, b"usb_strerror\0")?,
            };
            (loaded.usb_init)();
            Some(loaded)
        })
        .as_ref()
    }

    fn libusb0_lock() -> &'static Mutex<()> {
        static LOCK: OnceLock<Mutex<()>> = OnceLock::new();
        LOCK.get_or_init(|| Mutex::new(()))
    }

    fn c_buf_to_string(buf: &[u8]) -> String {
        let len = buf.iter().position(|&b| b == 0).unwrap_or(buf.len());
        String::from_utf8_lossy(&buf[..len]).trim().to_string()
    }

    fn strerror_string(api: &Libusb0Api) -> String {
        unsafe {
            let p = (api.usb_strerror)();
            if p.is_null() {
                "unknown error".to_string()
            } else {
                CStr::from_ptr(p).to_string_lossy().trim().to_string()
            }
        }
    }

    fn read_usb_string(api: &Libusb0Api, handle: *mut c_void, index: u8) -> Option<String> {
        if index == 0 {
            return None;
        }
        let mut buf = [0i8; 256];
        let rc = unsafe { (api.usb_get_string_simple)(handle, c_int::from(index), buf.as_mut_ptr(), buf.len()) };
        if rc <= 0 {
            return None;
        }
        let raw_len = (rc as usize).min(buf.len());
        let nul_len = buf[..raw_len]
            .iter()
            .position(|&b| b == 0)
            .unwrap_or(raw_len);
        let bytes: Vec<u8> = buf[..nul_len].iter().map(|&b| b as u8).collect();
        let s = String::from_utf8_lossy(&bytes).trim().to_string();
        if s.is_empty() { None } else { Some(s) }
    }

    unsafe fn parse_bulk_endpoints(dev: *mut UsbDevice) -> Option<(u8, u8, u8, u8)> {
        let desc = unsafe { &(*dev).descriptor };
        if desc.b_num_configurations == 0 || unsafe { (*dev).config.is_null() } {
            return None;
        }
        let cfg = unsafe { &*(*dev).config };
        if cfg.b_num_interfaces == 0 || cfg.interface.is_null() {
            return None;
        }
        let cfg_val = cfg.b_configuration_value;
        let iface = unsafe { &*cfg.interface };
        if iface.num_altsetting <= 0 || iface.altsetting.is_null() {
            return None;
        }
        let alt = unsafe { &*iface.altsetting };
        let iface_num = alt.b_interface_number;
        let num_ep = alt.b_num_endpoints as usize;
        if num_ep == 0 || alt.endpoint.is_null() {
            return None;
        }
        let mut ep_in = 0u8;
        let mut ep_out = 0u8;
        for idx in 0..num_ep {
            let ep = unsafe { &*alt.endpoint.add(idx) };
            if (ep.bm_attributes & USB_ENDPOINT_TYPE_MASK) == USB_ENDPOINT_TYPE_BULK {
                if (ep.b_endpoint_address & USB_ENDPOINT_DIR_MASK) != 0 {
                    ep_in = ep.b_endpoint_address;
                } else {
                    ep_out = ep.b_endpoint_address;
                }
            }
        }
        if ep_in == 0 || ep_out == 0 {
            return None;
        }
        Some((cfg_val, iface_num, ep_in, ep_out))
    }

    #[derive(Debug, Clone)]
    pub struct Libusb0Probe {
        pub filename: String,
        pub vid: u16,
        pub pid: u16,
        pub name: Option<String>,
        pub serial: Option<String>,
        pub available: bool,
        pub status: String,
    }

    pub fn probe_adapters() -> Vec<Libusb0Probe> {
        let Some(api) = api() else {
            return Vec::new();
        };
        let _guard = libusb0_lock().lock().unwrap_or_else(|e| e.into_inner());
        let mut out = Vec::new();
        unsafe {
            (api.usb_find_busses)();
            (api.usb_find_devices)();
            let mut bus = (api.usb_get_busses)();
            while !bus.is_null() {
                let mut dev = (*bus).devices;
                while !dev.is_null() {
                    let vid = (*dev).descriptor.id_vendor;
                    let pid = (*dev).descriptor.id_product;
                    if vid == ANT_VID && is_supported_ant_pid(pid) {
                        let filename = c_buf_to_string(&(*dev).filename);
                        let i_prod = (*dev).descriptor.i_product;
                        let i_ser = (*dev).descriptor.i_serial_number;
                        let endpoints = parse_bulk_endpoints(dev);
                        let handle = (api.usb_open)(dev);
                        let (name, serial, available, status) = if handle.is_null() {
                            (None, None, false, format!("Cannot open libusb0 device: {}", strerror_string(api)))
                        } else {
                            let name = read_usb_string(api, handle, i_prod);
                            let serial = read_usb_string(api, handle, i_ser);
                            let (available, status) = if let Some((cfg_val, iface_num, _, _)) = endpoints {
                                let _ = (api.usb_set_configuration)(handle, c_int::from(cfg_val));
                                let rc = (api.usb_claim_interface)(handle, c_int::from(iface_num));
                                if rc == 0 {
                                    let _ = (api.usb_release_interface)(handle, c_int::from(iface_num));
                                    (true, "Ready (libusb0)".to_string())
                                } else {
                                    let err = strerror_string(api);
                                    let msg = if err.to_ascii_lowercase().contains("busy")
                                        || err.to_ascii_lowercase().contains("used")
                                        || rc == -16
                                    {
                                        "In use by another app — close MyWhoosh / Garmin Express / Zwift".to_string()
                                    } else {
                                        format!("Cannot claim libusb0 interface ({rc}): {err}")
                                    };
                                    (false, msg)
                                }
                            } else {
                                (false, "ANT+ bulk endpoints not found on USB device".to_string())
                            };
                            let _ = (api.usb_close)(handle);
                            (name, serial, available, status)
                        };
                        out.push(Libusb0Probe {
                            filename,
                            vid,
                            pid,
                            name,
                            serial,
                            available,
                            status,
                        });
                    }
                    dev = (*dev).next;
                }
                bus = (*bus).next;
            }
        }
        out
    }

    pub struct Libusb0BackendHandle {
        api: &'static Libusb0Api,
        handle: *mut c_void,
        interface: u8,
        endpoint_in: u8,
        endpoint_out: u8,
    }

    unsafe impl Send for Libusb0BackendHandle {}

    impl Libusb0BackendHandle {
        pub fn open_matching(target_filename: Option<&str>) -> Result<(Self, String), String> {
            let api = api().ok_or_else(|| "libusb0.dll is not installed".to_string())?;
            let _guard = libusb0_lock().lock().unwrap_or_else(|e| e.into_inner());
            let mut last_err = "No ANT+ USB device found via libusb0".to_string();

            unsafe {
                (api.usb_find_busses)();
                (api.usb_find_devices)();
                let mut bus = (api.usb_get_busses)();
                while !bus.is_null() {
                    let mut dev = (*bus).devices;
                    while !dev.is_null() {
                        let vid = (*dev).descriptor.id_vendor;
                        let pid = (*dev).descriptor.id_product;
                        if vid == ANT_VID && is_supported_ant_pid(pid) {
                            let filename = c_buf_to_string(&(*dev).filename);
                            if let Some(wanted) = target_filename {
                                if filename != wanted {
                                    dev = (*dev).next;
                                    continue;
                                }
                            }
                            let Some((cfg_val, iface_num, ep_in, ep_out)) = parse_bulk_endpoints(dev) else {
                                last_err = format!("Bulk endpoints missing on {filename}");
                                dev = (*dev).next;
                                continue;
                            };
                            let handle = (api.usb_open)(dev);
                            if handle.is_null() {
                                last_err = format!("usb_open failed for {filename}: {}", strerror_string(api));
                                dev = (*dev).next;
                                continue;
                            }
                            let _ = (api.usb_set_configuration)(handle, c_int::from(cfg_val));
                            let rc = (api.usb_claim_interface)(handle, c_int::from(iface_num));
                            if rc == 0 {
                                let label = format!("libusb0:{filename}");
                                return Ok((
                                    Self {
                                        api,
                                        handle,
                                        interface: iface_num,
                                        endpoint_in: ep_in,
                                        endpoint_out: ep_out,
                                    },
                                    label,
                                ));
                            }
                            last_err = format!(
                                "usb_claim_interface failed for {filename} ({rc}): {}",
                                strerror_string(api)
                            );
                            let _ = (api.usb_close)(handle);
                        }
                        dev = (*dev).next;
                    }
                    bus = (*bus).next;
                }
            }
            Err(last_err)
        }
    }

    impl Drop for Libusb0BackendHandle {
        fn drop(&mut self) {
            unsafe {
                let _ = (self.api.usb_release_interface)(self.handle, c_int::from(self.interface));
                let _ = (self.api.usb_close)(self.handle);
            }
        }
    }

    impl UsbBackendHandle for Libusb0BackendHandle {
        fn read_bulk(&self, buf: &mut [u8], timeout: Duration) -> Result<usize, String> {
            let timeout_ms = timeout.as_millis().clamp(1, c_int::MAX as u128) as c_int;
            let rc = unsafe {
                (self.api.usb_bulk_read)(
                    self.handle,
                    c_int::from(self.endpoint_in),
                    buf.as_mut_ptr().cast(),
                    buf.len() as c_int,
                    timeout_ms,
                )
            };
            if rc >= 0 {
                Ok(rc as usize)
            } else if rc == LIBUSB0_ETIMEDOUT {
                Ok(0)
            } else {
                Err(format!("libusb0 read error ({rc}): {}", strerror_string(self.api)))
            }
        }

        fn write_bulk(&self, data: &[u8], timeout: Duration) -> Result<usize, String> {
            let timeout_ms = timeout.as_millis().clamp(1, c_int::MAX as u128) as c_int;
            let rc = unsafe {
                (self.api.usb_bulk_write)(
                    self.handle,
                    c_int::from(self.endpoint_out),
                    data.as_ptr().cast(),
                    data.len() as c_int,
                    timeout_ms,
                )
            };
            if rc >= 0 {
                Ok(rc as usize)
            } else {
                Err(format!("libusb0 write error ({rc}): {}", strerror_string(self.api)))
            }
        }
    }
}

pub fn list_ant_adapters() -> Vec<AdapterEntry> {
    let mut adapters = Vec::new();
    let Ok(devices) = rusb::devices() else {
        #[cfg(target_os = "windows")]
        {
            for p in win_libusb0::probe_adapters() {
                adapters.push(AdapterEntry {
                    name: p.name.unwrap_or_else(|| default_stick_name(p.pid).to_string()),
                    vid: p.vid,
                    pid: p.pid,
                    bus: 0,
                    address: 0,
                    serial: p.serial,
                    available: p.available,
                    status: p.status,
                    backend: "libusb0".to_string(),
                    target: format!("libusb0:{}", p.filename),
                });
            }
        }
        return adapters;
    };

    #[cfg(target_os = "windows")]
    let mut libusb0_probes = win_libusb0::probe_adapters();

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
        let mut name = default_stick_name(pid).to_string();
        let mut serial: Option<String> = None;
        #[allow(unused_mut)]
        let mut backend = "rusb".to_string();
        #[allow(unused_mut)]
        let mut target = format!("rusb:{bus}:{address}");

        let (available, status) = if !is_supported_ant_pid(pid) {
            (
                false,
                format!("Unsupported PID {vid:04X}:{pid:04X} (supported: 0FCF:1008, 0FCF:1009)"),
            )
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
                        Err(rusb::Error::Busy) => (
                            false,
                            "In use by another app — close MyWhoosh / Garmin Express / Zwift".to_string(),
                        ),
                        Err(rusb::Error::Access) => (
                            false,
                            "Blocked by driver or in use — close ANT+ apps or switch to WinUSB (see ? Help)"
                                .to_string(),
                        ),
                        Err(e) => (false, format!("Cannot claim USB interface: {e}")),
                    }
                }
                Err(rusb::Error::Access) => {
                    #[cfg(target_os = "windows")]
                    {
                        if let Some(pos) = libusb0_probes.iter().position(|p| p.vid == vid && p.pid == pid) {
                            let probe = libusb0_probes.remove(pos);
                            if let Some(pname) = probe.name {
                                name = pname;
                            }
                            serial = probe.serial;
                            backend = "libusb0".to_string();
                            target = format!("libusb0:{}", probe.filename);
                            (probe.available, probe.status)
                        } else {
                            (
                                false,
                                "Blocked by driver or in use — close ANT+ apps or switch to WinUSB (see ? Help)"
                                    .to_string(),
                            )
                        }
                    }
                    #[cfg(not(target_os = "windows"))]
                    {
                        (
                            false,
                            "Permission denied — add a udev rule for 0FCF:1008 (see ? Help)".to_string(),
                        )
                    }
                }
                Err(rusb::Error::Busy) => (false, "In use by another app — close ANT+ apps".to_string()),
                Err(e) => (false, format!("Cannot open USB device: {e}")),
            }
        };

        adapters.push(AdapterEntry {
            name,
            vid,
            pid,
            bus,
            address,
            serial,
            available,
            status,
            backend,
            target,
        });
    }

    #[cfg(target_os = "windows")]
    for probe in libusb0_probes {
        adapters.push(AdapterEntry {
            name: probe.name.unwrap_or_else(|| default_stick_name(probe.pid).to_string()),
            vid: probe.vid,
            pid: probe.pid,
            bus: 0,
            address: 0,
            serial: probe.serial,
            available: probe.available,
            status: probe.status,
            backend: "libusb0".to_string(),
            target: format!("libusb0:{}", probe.filename),
        });
    }

    adapters
}

fn open_rusb_handle(preferred_bus_addr: Option<(u8, u8)>) -> Result<(Box<dyn UsbBackendHandle>, String), String> {
    let devices = rusb::devices().map_err(|e| format!("USB enumeration failed: {e}"))?;
    let mut candidates = Vec::new();
    for dev in devices.iter() {
        let Ok(desc) = dev.device_descriptor() else {
            continue;
        };
        if desc.vendor_id() == ANT_VID && is_supported_ant_pid(desc.product_id()) {
            candidates.push(dev);
        }
    }
    if candidates.is_empty() {
        return Err("ANT USB device not found".to_string());
    }

    if let Some((bus, addr)) = preferred_bus_addr {
        candidates.sort_by_key(|d| if d.bus_number() == bus && d.address() == addr { 0 } else { 1 });
    }

    let mut last_err = String::new();
    for dev in candidates {
        match RusbBackendHandle::open_device(&dev) {
            Ok(h) => {
                let label = format!("rusb:{}:{}", dev.bus_number(), dev.address());
                return Ok((Box::new(h), label));
            }
            Err(e) => {
                last_err = format!("USB error: {e}");
            }
        }
    }
    Err(last_err)
}

fn open_usb_handle(preferred_target: Option<&str>) -> Result<(Box<dyn UsbBackendHandle>, String), String> {
    let preferred_bus_addr = preferred_target.and_then(|t| {
        let rest = t.strip_prefix("rusb:")?;
        let (b, a) = rest.split_once(':')?;
        Some((b.parse::<u8>().ok()?, a.parse::<u8>().ok()?))
    });

    #[cfg(target_os = "windows")]
    if let Some(libusb0_name) = preferred_target.and_then(|t| t.strip_prefix("libusb0:")) {
        if let Ok((h, label)) = win_libusb0::Libusb0BackendHandle::open_matching(Some(libusb0_name)) {
            return Ok((Box::new(h), label));
        }
    }

    match open_rusb_handle(preferred_bus_addr) {
        Ok(ok) => Ok(ok),
        Err(rusb_err) => {
            #[cfg(target_os = "windows")]
            {
                match win_libusb0::Libusb0BackendHandle::open_matching(None) {
                    Ok((h, label)) => return Ok((Box::new(h), label)),
                    Err(libusb0_err) if !libusb0_err.contains("not installed") => {
                        return Err(libusb0_err);
                    }
                    Err(_) => {}
                }
            }
            Err(rusb_err)
        }
    }
}

pub fn describe_ant_usb_error(open_err: &str) -> (i32, String) {
    let adapters = list_ant_adapters();
    if adapters.is_empty() {
        return (1, format!("ANT+ USB dongle unavailable: {open_err}"));
    }
    let summary: Vec<String> = adapters
        .iter()
        .map(|a| format!("{:04X}:{:04X} (bus {} addr {}) — {}", a.vid, a.pid, a.bus, a.address, a.status))
        .collect();
    let hint = if cfg!(target_os = "windows") {
        "Close other ANT+ apps (MyWhoosh/Garmin Express/Zwift), or check the ANT USB Stick 2 driver in Device Manager"
    } else {
        "On Linux, ensure a udev rule grants user read/write access to 0fcf:1008 and close other ANT+ apps"
    };
    (
        3,
        format!(
            "ANT+ USB dongle detected [{}] but could not be opened: {open_err}. {hint}",
            summary.join(", ")
        ),
    )
}

pub struct AntDeviceIo {
    tx: mpsc::Sender<AntMessage>,
    rx: mpsc::Receiver<AntMessage>,
    shutdown: Option<mpsc::Sender<()>>,
    adapter_label: String,
}

impl AntDeviceIo {
    pub fn open(preferred_target: Option<&str>) -> Result<Self, String> {
        let (usb, adapter_label) = open_usb_handle(preferred_target)?;
        let (device_tx, mut outgoing_rx) = mpsc::channel::<AntMessage>(64);
        let (incoming_tx, device_rx) = mpsc::channel::<AntMessage>(128);
        let (shutdown_tx, mut shutdown_rx) = mpsc::channel::<()>(1);

        thread::spawn(move || {
            let mut read_buf = [0u8; 256];
            let mut pending_data = Vec::new();

            loop {
                if shutdown_rx.try_recv().is_ok() {
                    break;
                }

                while let Ok(msg) = outgoing_rx.try_recv() {
                    let encoded = message::encode(&msg);
                    if usb.write_bulk(&encoded, USB_TIMEOUT).is_err() {
                        return;
                    }
                }

                match usb.read_bulk(&mut read_buf, USB_TIMEOUT) {
                    Ok(0) => {}
                    Ok(n) => {
                        pending_data.extend_from_slice(&read_buf[..n]);
                        while !pending_data.is_empty() {
                            match message::decode(&pending_data) {
                                Ok((msg, consumed)) => {
                                    pending_data.drain(..consumed);
                                    if incoming_tx.blocking_send(msg).is_err() {
                                        return;
                                    }
                                }
                                Err(AntError::InvalidMessage(_)) => break,
                                Err(_) => {
                                    pending_data.remove(0);
                                }
                            }
                        }
                    }
                    Err(_) => return,
                }

                thread::sleep(Duration::from_millis(1));
            }
        });

        Ok(Self {
            tx: device_tx,
            rx: device_rx,
            shutdown: Some(shutdown_tx),
            adapter_label,
        })
    }

    pub fn adapter_label(&self) -> &str {
        &self.adapter_label
    }

    pub async fn send(&self, msg: AntMessage) -> Result<(), String> {
        self.tx
            .send(msg)
            .await
            .map_err(|_| "ANT USB I/O channel closed".to_string())
    }

    pub async fn recv_timeout(&mut self, timeout: Duration) -> Result<AntMessage, AntError> {
        tokio::time::timeout(timeout, self.rx.recv())
            .await
            .map_err(|_| AntError::Timeout)?
            .ok_or(AntError::Disconnected)
    }

    pub async fn reset(&mut self) -> Result<(), String> {
        self.send(AntMessage::system_reset()).await?;
        let deadline = tokio::time::Instant::now() + Duration::from_secs(2);
        while tokio::time::Instant::now() < deadline {
            match self.recv_timeout(Duration::from_millis(100)).await {
                Ok(msg) if msg.msg_id == MessageId::StartupMessage => return Ok(()),
                Ok(_) | Err(AntError::Timeout) => {}
                Err(e) => return Err(format!("ANT reset error: {e}")),
            }
        }
        Err("ANT reset timed out waiting for startup message".to_string())
    }

    pub async fn query_capabilities(&mut self) -> (u8, bool) {
        if self
            .send(AntMessage::request_message(0, MessageId::Capabilities))
            .await
            .is_err()
        {
            return (8, false);
        }
        let deadline = tokio::time::Instant::now() + Duration::from_millis(600);
        while tokio::time::Instant::now() < deadline {
            match self.recv_timeout(Duration::from_millis(80)).await {
                Ok(msg) if msg.msg_id == MessageId::Capabilities && !msg.data.is_empty() => {
                    let max_channels = msg.data[0].clamp(4, 16);
                    let supports_ext_assign = msg.data.get(4).is_some_and(|b| (b & 0x20) != 0);
                    return (max_channels, supports_ext_assign);
                }
                Ok(_) | Err(AntError::Timeout) => {}
                Err(_) => break,
            }
        }
        (8, false)
    }
}

impl Drop for AntDeviceIo {
    fn drop(&mut self) {
        if let Some(shutdown) = self.shutdown.take() {
            let _ = shutdown.try_send(());
        }
    }
}
