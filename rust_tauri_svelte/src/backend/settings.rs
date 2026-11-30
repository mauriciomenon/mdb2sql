// NIVEL BASICO: Configuracoes do app num arquivo, como as outras 3 versoes: %APPDATA%\mdb2sql\rust-tauri-svelte.json
// (Linux: $XDG_CONFIG_HOME ou ~/.config). A tela recebe tudo ao abrir (script posto antes da pagina) e grava cada
// mudanca com o comando save_setting
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub type Settings = BTreeMap<String, String>;

pub fn path() -> Option<PathBuf> {
    let var = |name: &str| std::env::var_os(name).filter(|v| !v.is_empty()).map(PathBuf::from);
    let base = if cfg!(windows) {
        var("APPDATA")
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
}
