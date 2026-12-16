//! Speaker / headphone sink selection for the iMac audio path.
//!
//! Default (nothing configured): the worker plays to the PipeWire default sink
//! and volume/mute target @DEFAULT_AUDIO_SINK@, exactly as before. On a single
//! ALSA sink with Speaker and Headphones routes, WirePlumber already switches
//! the route on jack detection and wpctl set-volume follows the active route.
//!
//! /etc/monitoros/audio-output.env (loaded by systemd) can pin sinks by
//! PipeWire node.name. MONITOROS_HEADPHONE_SINK is only for drivers that expose
//! headphones as a separate sink; then the ALSA "Headphone Jack" control picks it.

use std::process::Command;

pub const DEFAULT_SINK: &str = "@DEFAULT_AUDIO_SINK@";
const DEFAULT_JACK_CARD: &str = "0";

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct AudioConfig {
    pub sink: Option<String>,
    pub headphone_sink: Option<String>,
    pub jack_card: String,
}

impl AudioConfig {
    pub fn from_env() -> Result<Self, String> {
        Self::parse(|key| std::env::var(key).ok())
    }

    fn parse(get: impl Fn(&str) -> Option<String>) -> Result<Self, String> {
        let name = |key: &str| -> Result<Option<String>, String> {
            match get(key).map(|value| value.trim().to_string()) {
                None => Ok(None),
                Some(value) if value.is_empty() => Ok(None),
                Some(value) if valid_node_name(&value) => Ok(Some(value)),
                Some(value) => Err(format!("{key}={value:?} is not a PipeWire node.name")),
            }
        };
        let jack_card = get("MONITOROS_HEADPHONE_JACK_CARD")
            .map(|value| value.trim().to_string())
            .filter(|value| !value.is_empty())
            .unwrap_or_else(|| DEFAULT_JACK_CARD.to_string());
        if !jack_card
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || byte == b'_')
        {
            return Err(format!(
                "MONITOROS_HEADPHONE_JACK_CARD={jack_card:?} is not an ALSA card"
            ));
        }
        Ok(Self {
            sink: name("MONITOROS_AUDIO_SINK")?,
            headphone_sink: name("MONITOROS_HEADPHONE_SINK")?,
            jack_card,
        })
    }

    /// The sink to use now, or None for the PipeWire default sink.
    /// Reads the jack control only when a separate headphone sink is configured.
    pub fn current_sink(&self) -> Option<&str> {
        let plugged = self
            .headphone_sink
            .as_ref()
            .and_then(|_| read_jack(&self.jack_card));
        select_sink(self, plugged)
    }

    /// wpctl target for volume/mute: the selected sink's numeric id, or the
    /// default sink when nothing is pinned or the pinned sink is missing.
    pub fn volume_target(&self) -> String {
        let Some(name) = self.current_sink() else {
            return DEFAULT_SINK.to_string();
        };
        let listed = Command::new("wpctl")
            .args(["list", "audio", "sinks"])
            .output()
            .ok()
            .filter(|output| output.status.success())
            .map(|output| String::from_utf8_lossy(&output.stdout).into_owned());
        match listed.as_deref().and_then(|text| sink_id(text, name)) {
            Some(id) => id.to_string(),
            None => {
                eprintln!("monitorosd: audio sink {name} not found; using {DEFAULT_SINK}");
                DEFAULT_SINK.to_string()
            }
        }
    }
}

/// Pure policy: headphone sink while the jack reports plugged, otherwise the
/// configured speaker/default sink. Unknown jack state keeps the speakers.
pub fn select_sink(config: &AudioConfig, headphones_plugged: Option<bool>) -> Option<&str> {
    match (&config.headphone_sink, headphones_plugged) {
        (Some(headphones), Some(true)) => Some(headphones),
        _ => config.sink.as_deref(),
    }
}

/// node.name values are interpolated into the ALSA device string
/// "pipewire:NODE=<name>", so only allow the characters PipeWire uses.
pub fn valid_node_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() < 256
        && name
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || b"._-:".contains(&byte))
}

/// Parses `amixer cget` output for a boolean jack control (": values=on").
pub fn parse_jack(text: &str) -> Option<bool> {
    text.lines()
        .find_map(|line| line.trim().strip_prefix(": values="))
        .and_then(|value| match value.split(',').next()? {
            "on" => Some(true),
            "off" => Some(false),
            _ => None,
        })
}

/// Parses `wpctl list audio sinks`: "ID\tNAME\tTYPE\t[*]" per line.
pub fn sink_id(text: &str, name: &str) -> Option<u32> {
    text.lines().find_map(|line| {
        let mut fields = line.split('\t');
        let id = fields.next()?.trim().parse().ok()?;
        (fields.next()? == name).then_some(id)
    })
}

fn read_jack(card: &str) -> Option<bool> {
    let output = Command::new("amixer")
        .args(["-c", card, "cget", "iface=CARD,name=Headphone Jack"])
        .output()
        .ok()?;
    if !output.status.success() {
        return None;
    }
    parse_jack(&String::from_utf8_lossy(&output.stdout))
}

pub fn describe(config: &AudioConfig) -> String {
    format!(
        "sink={} headphone_sink={} jack_card={}",
        config.sink.as_deref().unwrap_or("default"),
        config.headphone_sink.as_deref().unwrap_or("none"),
        config.jack_card
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;

    fn config(pairs: &[(&str, &str)]) -> Result<AudioConfig, String> {
        let map: HashMap<String, String> = pairs
            .iter()
            .map(|(key, value)| (key.to_string(), value.to_string()))
            .collect();
        AudioConfig::parse(|key| map.get(key).cloned())
    }

    #[test]
    fn empty_config_keeps_the_pipewire_default() {
        let config = config(&[]).unwrap();
        assert_eq!(
            config,
            AudioConfig {
                jack_card: "0".into(),
                ..Default::default()
            }
        );
        assert_eq!(select_sink(&config, None), None);
        assert_eq!(select_sink(&config, Some(true)), None);
        let blank = self::config(&[("MONITOROS_AUDIO_SINK", "  ")]).unwrap();
        assert_eq!(blank.sink, None);
    }

    #[test]
    fn headphone_sink_follows_the_jack_and_falls_back_to_speakers() {
        let config = config(&[
            (
                "MONITOROS_AUDIO_SINK",
                "alsa_output.pci-0000_00_1f.3.speaker",
            ),
            (
                "MONITOROS_HEADPHONE_SINK",
                "alsa_output.pci-0000_00_1f.3.headphones",
            ),
        ])
        .unwrap();
        assert_eq!(
            select_sink(&config, Some(true)),
            Some("alsa_output.pci-0000_00_1f.3.headphones")
        );
        assert_eq!(
            select_sink(&config, Some(false)),
            Some("alsa_output.pci-0000_00_1f.3.speaker")
        );
        assert_eq!(
            select_sink(&config, None),
            Some("alsa_output.pci-0000_00_1f.3.speaker")
        );

        let headphones_only = self::config(&[("MONITOROS_HEADPHONE_SINK", "hp")]).unwrap();
        assert_eq!(select_sink(&headphones_only, Some(true)), Some("hp"));
        assert_eq!(select_sink(&headphones_only, Some(false)), None);
    }

    #[test]
    fn node_names_cannot_inject_alsa_arguments() {
        assert!(valid_node_name(
            "alsa_output.pci-0000_00_1f.3.analog-stereo"
        ));
        for bad in ["", "a,SERVER=x", "a b", "a}", "a\"", "a'", "a\n"] {
            assert!(!valid_node_name(bad), "{bad:?}");
        }
        assert!(config(&[("MONITOROS_AUDIO_SINK", "x,ROLE=y")]).is_err());
        assert!(config(&[("MONITOROS_HEADPHONE_JACK_CARD", "0 -D")]).is_err());
        assert_eq!(
            config(&[("MONITOROS_HEADPHONE_JACK_CARD", "PCH")])
                .unwrap()
                .jack_card,
            "PCH"
        );
    }

    #[test]
    fn parses_amixer_jack_state() {
        let plugged = "numid=17,iface=CARD,name='Headphone Jack'\n  ; type=BOOLEAN,access=r-------,values=1\n  : values=on\n";
        assert_eq!(parse_jack(plugged), Some(true));
        assert_eq!(parse_jack(&plugged.replace("=on", "=off")), Some(false));
        assert_eq!(parse_jack("amixer: Cannot find the given element"), None);
    }

    #[test]
    fn parses_wpctl_sink_list() {
        let text =
            "48\talsa_output.speaker\tAudio/Sink\t*\n52\talsa_output.headphones\tAudio/Sink\t \n";
        assert_eq!(sink_id(text, "alsa_output.headphones"), Some(52));
        assert_eq!(sink_id(text, "alsa_output.speaker"), Some(48));
        assert_eq!(sink_id(text, "alsa_output"), None);
        assert_eq!(sink_id("", "x"), None);
    }
}
