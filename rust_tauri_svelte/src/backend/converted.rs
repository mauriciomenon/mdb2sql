// NIVEL BASICO: SQLite temporario da conversao do Access
// Ao abrir um .mdb/.accdb o app grava UMA vez um SQLite em <temp>/mdb2sql-rust-tauri-svelte/<pid>-<nome>.sqlite.
// Arquivo > Salvar copia esse arquivo para onde o usuario escolher; fechar, abrir outro ou reabrir apaga o que nao
// foi salvo, e so ao sair do programa a interface pergunta. Nunca fica orfao: Drop apaga o que nao foi salvo, a
// saida do app apaga os deste processo e a abertura seguinte apaga os de processos que ja terminaram (o app caiu).

use std::fs::File;
use std::path::{Path, PathBuf};

// subpasta propria desta versao dentro de cada pasta possivel
const FOLDER: &str = "mdb2sql-rust-tauri-svelte";

// NIVEL BASICO: Pastas possiveis do temporario, na ordem de uso: a temporaria do usuario (%TEMP% no Windows, $TMPDIR
// ou /tmp nos outros, como Python, Go e Zig; antes ~/.cache no Linux, revisao 1.4.1), a do sistema (%SystemRoot%\Temp,
// /tmp; repetida quando e a mesma, como no Go) e, por ultimo, a pasta do arquivo original (`beside`)
pub fn temp_dirs(beside: Option<&Path>) -> Vec<PathBuf> {
    let var = |name: &str| std::env::var_os(name).filter(|v| !v.is_empty()).map(PathBuf::from);
    let system = if cfg!(windows) { var("SystemRoot").map(|root| root.join("Temp")) } else { Some(PathBuf::from("/tmp")) };
    [Some(std::env::temp_dir()), system, beside.map(Path::to_path_buf)].into_iter().flatten().map(|dir| dir.join(FOLDER)).collect()
}

// prefixo dos temporarios deste processo
fn own_prefix() -> String {
    format!("{}-", std::process::id())
}

// NIVEL BASICO: Arquivo temporario novo e vazio "<pid>-<n>-<nome>" na primeira pasta de temp_dirs em que der para
// criar arquivo (a pasta e criada se faltar). `beside`: pasta do arquivo original, a ultima tentativa
pub fn new_temp_path(name: &str, beside: Option<&Path>) -> Result<PathBuf, String> {
    new_temp_in(&temp_dirs(beside), name)
}

// NIVEL TECNICO: create_new reserves the name atomically (no check-then-create); a name already taken (another
// test thread, a leftover) just moves to the next n. SQLite and the CSV writer open the empty file as new.
// A folder that cannot be created or written sends the file to the next one; the error is that of the last folder.
// Unix: mode 0600, kept by SQLite and the CSV writer (the default 0644 in /tmp let every user of the machine read the
// data); on Windows the user's temporary folder is already private.
pub(crate) fn new_temp_in(dirs: &[PathBuf], name: &str) -> Result<PathBuf, String> {
    static NEXT: std::sync::atomic::AtomicUsize = std::sync::atomic::AtomicUsize::new(1);
    let mut options = std::fs::OpenOptions::new();
    options.write(true).create_new(true);
    #[cfg(unix)]
    std::os::unix::fs::OpenOptionsExt::mode(&mut options, 0o600);
    let mut failed = String::from("no temporary folder");
    'dirs: for dir in dirs {
        if let Err(e) = std::fs::create_dir_all(dir) {
            failed = format!("{}: {e}", dir.display());
            continue;
        }
        loop {
            let n = NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
            let path = dir.join(format!("{}{n}-{name}", own_prefix()));
            match options.open(&path) {
                Ok(_) => return Ok(path),
                Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => continue,
                Err(e) => {
                    failed = format!("{}: {e}", path.display());
                    continue 'dirs;
                }
            }
        }
    }
    Err(failed)
}

// NIVEL BASICO: Versao de um arquivo: caminho completo, tamanho e data de modificacao ("caminho|bytes|ns"); None se o
// arquivo nao existe ou nao da para ler. A interface guarda a chave do Access e a do SQLite salvo dele: enquanto as duas
// forem as mesmas, abrir o Access abre o SQLite salvo, sem converter de novo (como o Go)
// NIVEL TECNICO: Windows paths compare case-insensitively, so the path is lowercased there (same as Go's fileKey)
// Termina com a versao do conversor: o convertido lembrado de uma versao antiga (que lia Numeric como texto) nao vale
// mais e o Access e convertido de novo (secao 19 b)
pub fn file_key(path: &Path) -> Option<String> {
    let meta = std::fs::metadata(path).ok().filter(|m| m.is_file())?;
    let modified = meta.modified().ok()?.duration_since(std::time::UNIX_EPOCH).ok()?.as_nanos();
    let full = path.canonicalize().ok()?.to_string_lossy().into_owned();
    let full = full.strip_prefix(r"\\?\").map(str::to_string).unwrap_or(full);
    let full = if cfg!(windows) { full.to_lowercase() } else { full };
    Some(format!("{full}|{}|{modified}|converter {CONVERTER_VERSION}", meta.len()))
}

// sobe quando a conversao do Access muda (2: os tipos do Access, secao 19 a)
pub const CONVERTER_VERSION: u32 = 2;

// NIVEL BASICO: SQLite convertido ainda nao salvo; sumir com ele (drop) apaga o arquivo
pub struct Converted {
    path: PathBuf,
    // Windows: o arquivo fica aberto sem compartilhar a exclusao, entao a limpeza de outra instancia do app nao
    // consegue apagar um temporario em uso
    _guard: Option<File>,
}

impl Converted {
    // `path` ja gravado e fechado pelo rusqlite
    pub fn new(path: PathBuf) -> Self {
        let guard = lock(&path);
        Converted { path, _guard: guard }
    }

    // a sessao le o DuckDB da conversao, nao este arquivo: o caminho serve para copiar (Salvar) e recusar como destino
    pub fn path(&self) -> &Path {
        &self.path
    }

    // NIVEL BASICO: Pasta do temporario quando ele ficou ao lado do arquivo original (as duas pastas temporarias
    // falharam); a interface guarda para limpar as sobras ali na proxima abertura do app
    pub fn beside(&self) -> Option<&Path> {
        self.path.parent().filter(|dir| !temp_dirs(None).iter().any(|temp| temp == dir))
    }
}

impl Drop for Converted {
    fn drop(&mut self) {
        self._guard = None;
        // drop nao tem a quem devolver o erro: um arquivo que nao sair (preso por outro programa) tem o prefixo deste
        // processo e a saida do app (remove_own) ou a proxima abertura (clean_stale) o apaga
        let _ = std::fs::remove_file(&self.path);
        // ao lado do original nao fica nem a subpasta vazia (remove_dir so apaga pasta vazia: com outro arquivo dentro,
        // falhar e o certo)
        if let Some(dir) = self.beside() {
            let _ = std::fs::remove_dir(dir);
        }
    }
}

#[cfg(windows)]
fn lock(path: &Path) -> Option<File> {
    use std::os::windows::fs::OpenOptionsExt;
    // FILE_SHARE_READ: outros podem ler, ninguem apaga nem escreve enquanto este processo vive
    std::fs::OpenOptions::new().read(true).share_mode(0x1).open(path).ok()
}

#[cfg(not(windows))]
fn lock(_: &Path) -> Option<File> {
    None
}

// o processo do prefixo <pid>- ainda roda? (Windows: o arquivo travado ja impede a exclusao; ver lock)
#[cfg(unix)]
fn alive(pid: u32) -> bool {
    std::process::Command::new("kill")
        .args(["-0", &pid.to_string()])
        .stderr(std::process::Stdio::null())
        .status()
        .is_ok_and(|s| s.success())
}

#[cfg(not(unix))]
fn alive(_: u32) -> bool {
    false
}

// NIVEL BASICO: Na abertura do app: apaga os temporarios de processos que ja terminaram; devolve quantos apagou
pub fn clean_stale(dir: &Path) -> usize {
    let own = std::process::id();
    let Ok(entries) = std::fs::read_dir(dir) else { return 0 };
    let mut removed = 0;
    for entry in entries.flatten() {
        let name = entry.file_name().to_string_lossy().into_owned();
        let pid = name.split_once('-').and_then(|(pid, _)| pid.parse::<u32>().ok());
        if pid.is_some_and(|pid| pid != own && !alive(pid)) && std::fs::remove_file(entry.path()).is_ok() {
            removed += 1;
        }
    }
    removed
}

// NIVEL BASICO: Na abertura do app: apaga as sobras nas pastas temporarias e nas pastas ao lado de arquivos originais
// que a interface guardou (`beside`; so vale pasta com o nome da subpasta do app, e vazia ela some). No Linux limpa
// tambem a pasta antiga da 1.4.0 (~/.cache), que a 1.4.1 deixou de usar. Devolve quantos arquivos apagou (linha do Log)
pub fn clean_all(beside: &[String]) -> usize {
    let mut removed: usize = temp_dirs(None).iter().map(|dir| clean_stale(dir)).sum();
    #[cfg(target_os = "linux")]
    if let Some(dir) = old_cache_dir(|name| std::env::var_os(name)) {
        removed += clean_dir(&dir);
    }
    for dir in beside.iter().map(Path::new).filter(|dir| dir.file_name().is_some_and(|name| name == FOLDER)) {
        removed += clean_dir(dir);
    }
    removed
}

// NIVEL BASICO: Apaga as sobras de uma pasta do app e, se ficar vazia, a pasta (com um temporario de outra instancia
// aberto dentro, remove_dir falha e isso e o certo); devolve quantos arquivos apagou
pub(crate) fn clean_dir(dir: &Path) -> usize {
    let removed = clean_stale(dir);
    let _ = std::fs::remove_dir(dir);
    removed
}

// pasta do temporario da 1.4.0 no Linux: $XDG_CACHE_HOME ou ~/.cache (`var` le uma variavel de ambiente)
#[cfg(any(test, target_os = "linux"))]
pub(crate) fn old_cache_dir(var: impl Fn(&str) -> Option<std::ffi::OsString>) -> Option<PathBuf> {
    let var = |name: &str| var(name).filter(|v| !v.is_empty());
    // um $XDG_CACHE_HOME relativo nao vale (XDG): a limpeza nunca olha uma pasta dentro da pasta atual
    let base = var("XDG_CACHE_HOME").map(PathBuf::from).filter(|dir| dir.is_absolute()).or_else(|| var("HOME").map(|home| PathBuf::from(home).join(".cache")))?;
    Some(base.join(FOLDER))
}

// NIVEL BASICO: Na saida do app: apaga os temporarios deste processo (inclusive uma conversao interrompida)
pub fn remove_own(dir: &Path) {
    let prefix = own_prefix();
    for entry in std::fs::read_dir(dir).into_iter().flatten().flatten() {
        if entry.file_name().to_string_lossy().starts_with(&prefix) {
            // o app esta saindo: um arquivo preso por outro programa a proxima abertura (clean_stale) apaga
            let _ = std::fs::remove_file(entry.path());
        }
    }
}
