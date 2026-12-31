MDB2SQL - BUILD, PRODUTOS E LIMPEZA (raiz)
==========================================
O repositorio tem cinco subprojetos independentes. Cada um tem o proprio README-BUILD.txt com os
detalhes (cpp_qt6: README.md); aqui fica so o mapa. Nao ha build na raiz.


1. UM COMANDO POR SUBPROJETO (Windows 11 amd64)
-----------------------------------------------
  pwsh -NoProfile -File python_pyqt6\build_w11_amd64.ps1        -> python_pyqt6\dist\w11\amd64\
  pwsh -NoProfile -File go_wails_react\build_w11_amd64.ps1      -> go_wails_react\dist\w11\amd64\
  pwsh -NoProfile -File rust_tauri_svelte\build_w11_amd64.ps1   -> rust_tauri_svelte\dist\w11\amd64\
  pwsh -NoProfile -File zig_imgui\build_w11_amd64.ps1           -> zig_imgui\dist\w11\amd64\
  pwsh -NoProfile -File cpp_qt6\scripts\package_w11.ps1        -> cpp_qt6\dist\w11\amd64\

  Cada comando limpa, baixa as ferramentas fixas para <subprojeto>\.tools\ (sha256 conferido), compila,
  roda os testes e so no fim troca dist\w11\amd64\. Imprime "Source: <tag>-<n>-g<commit>[-dirty]".
  Rode cada um num pwsh novo. Codigos de saida: 0 ok, 1 falha, 2 maquina errada.
  Debian amd64 pelo WSL: pwsh -NoProfile -File <subprojeto>\build_debian_amd64_wsl.ps1 -> <subprojeto>\dist\debian\amd64\
  (.deb e .zip; arvore commitada; docs\SetupDebian.md tem a preparacao da maquina).
  Arch e FreeBSD (so cpp_qt6): scripts\build_arch.sh e scripts\build_freebsd.sh, na propria maquina.
  Entrega: a copia final fica sempre em <subprojeto>\dist\<sistema>\amd64\ do clone do Windows (w11, debian, arch, freebsd).
  O clone no Debian, no Arch ou no FreeBSD so compila; o pacote volta para ca conferido por sha256.
  Sem os testes e sem recompilar o Rust do zero: na pasta do subprojeto (ex.: cd rust_tauri_svelte), rode
  scripts\setup_tools.ps1, scripts\build_w11.ps1 e scripts\package_w11.ps1. go_wails_react e rust_tauri_svelte
  dividem o node_modules da raiz do repositorio (workspace pnpm), ligado ao store de um deles: antes do setup_tools do
  outro, apague node_modules da raiz e o do subprojeto (o pnpm para com ERR_PNPM_UNEXPECTED_STORE; visto em 17/12).


2. PRODUTOS (nome: mdb2sql-<versao>-<commit>-w11-amd64-<stack>...; <commit> ganha -dirty com alteracao na arvore)
---------------------------------------------------------
  Padrao em Windows: executavel unico, .zip da pasta do app e instalador. Hoje:

  Subprojeto          executavel unico   .zip      instalador
  python_pyqt6        sim                sim       sim (NSIS, por usuario)
  go_wails_react      sim                sim       sim (NSIS do Wails)
  rust_tauri_svelte   sim                sim       sim (NSIS .exe e MSI)
  zig_imgui           sim                sim       sim (NSIS, por usuario)
  cpp_qt6             sim                sim       sim (NSIS, por usuario)

  Todos os subprojetos geram os tres produtos (1.1.1). Detalhes no scripts\package_w11.ps1 de cada subprojeto (nomes ja definidos no README-BUILD.txt
  de cada um).


3. LIMPEZA
----------
  <subprojeto>\clean.ps1 [-Dist]   (clean.sh [--dist] em python_pyqt6, go_wails_react e rust_tauri_svelte)
  .tools\ de cada subprojeto nunca e apagado pelo clean.


4. PRE-REQUISITOS DO SISTEMA (o resto vem para .tools\)
-------------------------------------------------------
  python_pyqt6        uv
  go_wails_react      Node.js 22+, WebView2 (o pnpm vem para .tools\, nunca no sistema)
  rust_tauri_svelte   rustup, Visual Studio Build Tools (C++ + Windows SDK), Node.js, WebView2 (pnpm em .tools\)
  zig_imgui           nada alem do PowerShell 7 e do tar.exe do Windows
  Guias de instalacao: docs\SetupWindows11.md, docs\SetupWindows.md, docs\SetupDebian.md.
