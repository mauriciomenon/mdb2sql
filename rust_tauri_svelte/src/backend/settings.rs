// NIVEL BASICO: Configuracoes do app num arquivo, como as outras 3 versoes: %APPDATA%\mdb2sql\rust-tauri-svelte.json
// (macOS: ~/Library/Application Support, como o os.UserConfigDir do Go; Linux: $XDG_CONFIG_HOME ou ~/.config). A tela
// recebe tudo ao abrir (script posto antes da pagina) e grava cada mudanca com o comando save_setting
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub type Settings = BTreeMap<String, String>;

pub fn path() -> Option<PathBuf> {
    path_in(|name| std::env::var_os(name).filter(|v| !v.is_empty()).map(PathBuf::from))
}

// o arquivo pelas variaveis de ambiente (var: nome -> valor nao vazio) do sistema deste build
fn path_in(var: impl Fn(&str) -> Option<PathBuf>) -> Option<PathBuf> {
    let base = if cfg!(windows) {
        var("APPDATA")
    } else if cfg!(target_os = "macos") {
        var("HOME").map(|home| home.join("Library").join("Application Support"))
    } else {
        var("XDG_CONFIG_HOME").or_else(|| var("HOME").map(|home| home.join(".config")))
    }?;
    Some(base.join("mdb2sql").join("rust-tauri-svelte.json"))
}

// arquivo ausente ou ilegivel: os padroes (nada gravado)
pub fn load(path: &Path) -> Settings {
    std::fs::read_to_string(path).ok().and_then(|text| serde_json::from_str(&text).ok()).unwrap_or_default()
}

// grava num temporario e troca: uma queda no meio nunca deixa o arquivo pela metade
pub fn save(path: &Path, all: &Settings) -> Result<(), String> {
    if let Some(dir) = path.parent() {
        std::fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    }
    let tmp = path.with_extension("json.tmp");
    let text = serde_json::to_string_pretty(all).map_err(|e| e.to_string())?;
    std::fs::write(&tmp, text).map_err(|e| e.to_string())?;
    std::fs::rename(&tmp, path).map_err(|e| e.to_string())
}

// o script que a pagina recebe antes de rodar: window.__MDB2SQL_SETTINGS__ = {...}
pub fn init_script(all: &Settings) -> String {
    format!("window.__MDB2SQL_SETTINGS__ = {};", serde_json::to_string(all).unwrap_or_else(|_| "{}".into()))
}

// NIVEL BASICO: Pasta em que Arquivo > Abrir comeca (1.5.1): a das Preferencias (mdb2sql.defaultDir) se ela existe;
// senao Downloads; senao a do usuario. Nao e mais a ultima pasta usada: uma exportacao a mudava (vazio nao e pasta)
pub fn default_open_dir(chosen: &str, downloads: Option<PathBuf>, home: Option<PathBuf>) -> PathBuf {
    [Some(PathBuf::from(chosen)), downloads].into_iter().flatten().find(|dir| dir.is_dir()).or(home).unwrap_or_default()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn saves_loads_and_survives_a_bad_file() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("mdb2sql").join("rust-tauri-svelte.json");
        assert!(load(&file).is_empty()); // sem arquivo: os padroes
        let mut all = Settings::new();
        all.insert("mdb2sql.termMatch".into(), "contains".into());
        all.insert("mdb2sql.navWidth".into(), "300".into());
        save(&file, &all).unwrap();
        assert_eq!(load(&file), all);
        assert!(!file.with_extension("json.tmp").exists());
        assert_eq!(init_script(&all), r#"window.__MDB2SQL_SETTINGS__ = {"mdb2sql.navWidth":"300","mdb2sql.termMatch":"contains"};"#);
        std::fs::write(&file, "{ not json").unwrap();
        assert!(load(&file).is_empty()); // arquivo estragado: os padroes, sem cair
    }

    // revisao 1.4.1: a pasta de configuracao do sistema deste build (Windows %APPDATA%; macOS ~/Library/Application
    // Support, como o Go; Linux $XDG_CONFIG_HOME ou ~/.config); sem a variavel, nenhum arquivo
    #[test]
    fn settings_folder_of_this_system() {
        let env = |vars: &'static [(&'static str, &'static str)]| {
            move |name: &str| vars.iter().find(|(key, _)| *key == name).map(|(_, value)| PathBuf::from(value))
        };
        let file = |base: PathBuf| Some(base.join("mdb2sql").join("rust-tauri-svelte.json"));
        let all = env(&[("APPDATA", "appdata"), ("HOME", "home"), ("XDG_CONFIG_HOME", "xdg")]);
        let home_only = env(&[("HOME", "home")]);
        if cfg!(windows) {
            assert_eq!(path_in(all), file("appdata".into()));
            assert_eq!(path_in(home_only), None);
        } else if cfg!(target_os = "macos") {
            let support = Path::new("home").join("Library").join("Application Support");
            assert_eq!(path_in(all), file(support.clone()));
            assert_eq!(path_in(home_only), file(support));
        } else {
            assert_eq!(path_in(all), file("xdg".into()));
            assert_eq!(path_in(home_only), file(Path::new("home").join(".config")));
        }
        assert_eq!(path_in(env(&[])), None);
    }

    // 1.5.1: a pasta escolhida que existe; vazia ou sumida, Downloads; sem Downloads, a do usuario; sem nenhuma, vazio
    #[test]
    fn open_dir_is_the_chosen_folder_then_downloads_then_home() {
        let dir = tempfile::tempdir().unwrap();
        let (chosen, downloads, home, gone) = (dir.path().join("bancos"), dir.path().join("Downloads"), dir.path().join("home"), dir.path().join("gone"));
        std::fs::create_dir(&chosen).unwrap();
        std::fs::create_dir(&downloads).unwrap();
        let open = |chosen: &Path, downloads: &Path| default_open_dir(chosen.to_str().unwrap(), Some(downloads.to_path_buf()), Some(home.clone()));
        assert_eq!(open(&chosen, &downloads), chosen);
        assert_eq!(open(Path::new(""), &downloads), downloads);
        assert_eq!(open(&gone, &downloads), downloads);
        assert_eq!(open(Path::new(""), &gone), home);
        assert_eq!(default_open_dir("", None, None), PathBuf::new());
    }
}
