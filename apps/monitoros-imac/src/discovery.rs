use mdns_sd::{IfKind, ServiceDaemon, ServiceInfo};
use std::collections::HashMap;
use std::io;
use std::path::Path;
use std::time::Duration;

pub const SERVICE_TYPE: &str = "_monitoros._tcp.local.";
const INSTANCE_NAME: &str = "monitorOS iMac";
const HOST_NAME: &str = "monitoros-imac.local.";
/// Written by scripts/install-storage. Only then is SMB advertised, so Finder
/// never shows a share that is not there.
pub const STORAGE_MARKER: &str = "/etc/samba/monitoros.conf";
const SMB_SERVICE_TYPE: &str = "_smb._tcp.local.";
const SMB_PORT: u16 = 445;

/// Services to advertise: always monitorOS, plus SMB when storage is set up.
pub fn services(port: u16, storage: bool) -> Vec<(&'static str, u16)> {
    let mut services = vec![(SERVICE_TYPE, port)];
    if storage {
        services.push((SMB_SERVICE_TYPE, SMB_PORT));
    }
    services
}

fn service_info(service_type: &str, port: u16, interface: &str) -> io::Result<ServiceInfo> {
    let mut service = ServiceInfo::new(
        service_type,
        INSTANCE_NAME,
        HOST_NAME,
        (),
        port,
        None::<HashMap<String, String>>,
    )
    .map_err(mdns_error)?
    .enable_addr_auto();
    service.set_interfaces(vec![IfKind::Name(interface.to_string())]);
    service.set_link_local_only(true);
    Ok(service)
}

pub struct Advertiser {
    daemon: ServiceDaemon,
}

impl Advertiser {
    pub fn start(interface: &str, port: u16) -> io::Result<Self> {
        let daemon = ServiceDaemon::new().map_err(mdns_error)?;
        daemon.set_ip_check_interval(1).map_err(mdns_error)?;

        let storage = Path::new(STORAGE_MARKER).exists();
        for (service_type, service_port) in services(port, storage) {
            daemon
                .register(service_info(service_type, service_port, interface)?)
                .map_err(mdns_error)?;
            println!(
                "monitorosd: advertising {service_type} port={service_port} on {interface} (link-local only)"
            );
        }

        Ok(Self { daemon })
    }
}

impl Drop for Advertiser {
    fn drop(&mut self) {
        match self.daemon.shutdown() {
            Ok(status) => {
                let _ = status.recv_timeout(Duration::from_secs(1));
            }
            Err(error) => {
                eprintln!("monitorosd: Bonjour shutdown failed: {error}");
            }
        }
    }
}

fn mdns_error(error: mdns_sd::Error) -> io::Error {
    io::Error::other(format!("Bonjour/mDNS: {error}"))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn smb_is_advertised_only_with_storage() {
        assert_eq!(services(5202, false), vec![(SERVICE_TYPE, 5202)]);
        assert_eq!(
            services(5202, true),
            vec![(SERVICE_TYPE, 5202), ("_smb._tcp.local.", 445)]
        );
        let smb = service_info("_smb._tcp.local.", 445, "thunderbolt0").unwrap();
        assert_eq!(smb.get_type(), "_smb._tcp.local.");
        assert_eq!(smb.get_hostname(), HOST_NAME);
        assert!(smb.is_addr_auto());
    }

    #[test]
    fn service_contract_is_interface_scoped_link_local() {
        let mut service = ServiceInfo::new(
            SERVICE_TYPE,
            INSTANCE_NAME,
            HOST_NAME,
            (),
            5202,
            None::<HashMap<String, String>>,
        )
        .unwrap()
        .enable_addr_auto();
        service.set_interfaces(vec![IfKind::Name("thunderbolt0".to_string())]);
        service.set_link_local_only(true);

        assert_eq!(service.get_type(), SERVICE_TYPE);
        assert_eq!(service.get_port(), 5202);
        assert_eq!(service.get_hostname(), HOST_NAME);
        assert!(service.get_addresses().is_empty());
        assert!(service.is_addr_auto());
    }
}
