use serde::{Deserialize, Serialize};
use std::env;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct Config {
    pub general: General,
    pub layout: Layout,
    pub appearance: Appearance,
    pub keybindings: Keybindings,
}

impl Default for Config {
    fn default() -> Self {
        Self {
            general: General::default(),
            layout: Layout::default(),
            appearance: Appearance::default(),
            keybindings: Keybindings::default(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct General {
    pub name: String,
}

impl Default for General {
    fn default() -> Self {
        Self {
            name: "SilenWM".into(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct Layout {
    pub mode: String,
    pub master_ratio: f32,
    pub outer_gap: u32,
    pub inner_gap: u32,
}

impl Default for Layout {
    fn default() -> Self {
        Self {
            mode: "hybrid".into(),
            master_ratio: 0.60,
            outer_gap: 8,
            inner_gap: 6,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct Appearance {
    pub border_width: u32,
    pub focused_border: String,
    pub unfocused_border: String,
    pub background: String,
}

impl Default for Appearance {
    fn default() -> Self {
        Self {
            border_width: 2,
            focused_border: "#A3A58A".into(),
            unfocused_border: "#45483E".into(),
            background: "#131410".into(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct Keybindings {
    pub terminal: String,
    pub launcher: String,
    pub close_window: String,
    pub terminal_command: String,
}

impl Default for Keybindings {
    fn default() -> Self {
        Self {
            terminal: "Super+Return".into(),
            launcher: "Super+Space".into(),
            close_window: "Super+Q".into(),
            terminal_command: "alacritty".into(),
        }
    }
}

impl Config {
    pub fn validate(&mut self) {
        if !(0.1..=0.9).contains(&self.layout.master_ratio) {
            eprintln!(
                "silenwm: master_ratio {} is outside 0.1..=0.9; using 0.60",
                self.layout.master_ratio
            );
            self.layout.master_ratio = 0.60;
        }

        self.layout.outer_gap = self.layout.outer_gap.min(256);
        self.layout.inner_gap = self.layout.inner_gap.min(256);
        self.appearance.border_width = self.appearance.border_width.min(32);

        if !matches!(self.layout.mode.as_str(), "tiling" | "floating" | "hybrid") {
            eprintln!(
                "silenwm: unknown layout mode {:?}; using hybrid",
                self.layout.mode
            );
            self.layout.mode = "hybrid".into();
        }

        for (name, value) in [
            ("focused_border", &mut self.appearance.focused_border),
            ("unfocused_border", &mut self.appearance.unfocused_border),
            ("background", &mut self.appearance.background),
        ] {
            if parse_color(value).is_none() {
                eprintln!("silenwm: invalid {name} color {value:?}; using default");
                *value = match name {
                    "focused_border" => Appearance::default().focused_border,
                    "unfocused_border" => Appearance::default().unfocused_border,
                    _ => Appearance::default().background,
                };
            }
        }
    }

    pub fn to_toml(&self) -> Result<String, toml::ser::Error> {
        toml::to_string_pretty(self)
    }
}

pub fn parse_color(value: &str) -> Option<[f32; 3]> {
    let value = value.trim().trim_start_matches('#');
    let (r, g, b) = match value.len() {
        3 => (
            u8::from_str_radix(&value[0..1].repeat(2), 16).ok()?,
            u8::from_str_radix(&value[1..2].repeat(2), 16).ok()?,
            u8::from_str_radix(&value[2..3].repeat(2), 16).ok()?,
        ),
        6 => (
            u8::from_str_radix(&value[0..2], 16).ok()?,
            u8::from_str_radix(&value[2..4], 16).ok()?,
            u8::from_str_radix(&value[4..6], 16).ok()?,
        ),
        _ => return None,
    };

    Some([r as f32 / 255.0, g as f32 / 255.0, b as f32 / 255.0])
}

pub fn user_config_path() -> Option<PathBuf> {
    if let Some(path) = env::var_os("SILENWM_CONFIG") {
        return Some(PathBuf::from(path));
    }

    let base = env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))?;

    Some(base.join("silenwm").join("config.toml"))
}

pub fn system_config_path() -> PathBuf {
    PathBuf::from("/etc/silenwm/config.toml")
}

pub fn load() -> Result<Config, Box<dyn std::error::Error>> {
    if let Some(path) = env::var_os("SILENWM_CONFIG") {
        return load_from_path(Path::new(&path));
    }

    let user_path = user_config_path().ok_or("could not determine the user configuration path")?;
    if user_path.exists() {
        return load_from_path(&user_path);
    }

    let system_path = system_config_path();
    let mut config = if system_path.exists() {
        load_from_path(&system_path)?
    } else {
        Config::default()
    };
    config.validate();

    if let Err(error) = write_config(&user_path, &config) {
        eprintln!(
            "silenwm: could not create default configuration at {}: {error}",
            user_path.display()
        );
    }

    Ok(config)
}

pub fn load_from_path(path: &Path) -> Result<Config, Box<dyn std::error::Error>> {
    let contents = fs::read_to_string(path)?;
    let mut config: Config = toml::from_str(&contents)?;
    config.validate();
    Ok(config)
}

fn write_config(path: &Path, config: &Config) -> Result<(), Box<dyn std::error::Error>> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }

    fs::write(path, config.to_toml()?)?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn missing_values_use_defaults() {
        let config: Config = toml::from_str("[layout]\nmaster_ratio = 0.5\n").unwrap();
        assert_eq!(config.general.name, "SilenWM");
        assert_eq!(config.layout.master_ratio, 0.5);
        assert_eq!(config.layout.outer_gap, 8);
        assert_eq!(config.appearance.border_width, 2);
        assert_eq!(config.keybindings.terminal_command, "alacritty");
    }

    #[test]
    fn invalid_values_are_clamped() {
        let mut config = Config::default();
        config.layout.master_ratio = 4.0;
        config.layout.outer_gap = 10_000;
        config.appearance.border_width = 1_000;
        config.appearance.focused_border = "not-a-color".into();
        config.validate();

        assert_eq!(config.layout.master_ratio, 0.60);
        assert_eq!(config.layout.outer_gap, 256);
        assert_eq!(config.appearance.border_width, 32);
        assert_eq!(config.appearance.focused_border, "#A3A58A");
    }

    #[test]
    fn parses_colors() {
        assert_eq!(parse_color("#000000"), Some([0.0, 0.0, 0.0]));
        assert_eq!(parse_color("ffffff"), Some([1.0, 1.0, 1.0]));
        assert_eq!(
            parse_color("#abc"),
            Some([
                0xaa as f32 / 255.0,
                0xbb as f32 / 255.0,
                0xcc as f32 / 255.0
            ])
        );
        assert_eq!(parse_color("#12345"), None);
        assert_eq!(parse_color("#gggggg"), None);
    }

    #[test]
    fn default_config_round_trips() {
        let config = Config::default();
        let text = config.to_toml().unwrap();
        let parsed: Config = toml::from_str(&text).unwrap();
        assert_eq!(parsed.layout.master_ratio, config.layout.master_ratio);
        assert_eq!(parsed.appearance.background, config.appearance.background);
    }
}
