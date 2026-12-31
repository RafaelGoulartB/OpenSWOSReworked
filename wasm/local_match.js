// Standalone offline match build. Hold the real game's entry point until its
// data is ready. The selected files live only in this tab's in-memory FS.
Module['arguments'] = ['--gameplay=realistic', '--no-intro', '--no-image-reels', '--no-load-pause'];
Module['preRun'] = Module['preRun'] || [];
Module['preRun'].push(function chooseMatchAssets() {
  addRunDependency('match-assets');
  document.title = 'OpenSWOS · Amistoso';
  const dialog = document.createElement('dialog');
  dialog.id = 'matchAssets';
  dialog.lang = 'pt-BR';
  dialog.setAttribute('aria-labelledby', 'matchTitle');
  dialog.innerHTML = `
    <style>
      #matchAssets::backdrop { background: #102333; }
      #matchAssets {
        box-sizing: border-box; width: min(94vw, 31rem); max-height: 94dvh;
        padding: clamp(18px, 4vw, 32px); color: #f4faf5; background: #163146;
        font: 16px/1.45 system-ui,sans-serif; border: 1px solid #36566a; border-radius: 15px;
      }
      #matchAssets header { display: flex; align-items: center; gap: 12px; }
      #matchAssets strong { color: #7cf6c6; letter-spacing: .08em; font-size: 14px; }
      #matchAssets h1 { font-size: 2rem; margin: 1rem 0 .5rem; letter-spacing: -.04em; }
      #matchAssets p { margin: .5rem 0 1rem; color: #d3e2ec; }
      #matchAssets code { color: #fff; font-size: .9em; }
      #matchAssets button { width: 100%; border-radius: 7px; border: 0; padding: 14px;
        font: 700 1rem system-ui; background: #7cf6c6; color: #102333; cursor: pointer; }
      #matchAssets button:hover { background: #afffdb; }
      #matchAssets button:focus-visible { outline: 2px solid white; outline-offset: 3px; }
      #matchAssets small { display: block; margin-top: .75rem; color: #bdd3e1; }
      #matchAssets [role=status] { color: #ffda60; overflow-wrap: anywhere; margin-top: .75rem; }
      #matchAssets a { color: #7cf6c6; }
      #matchAssets summary { cursor: pointer; }
      #matchAssets details { margin-top: 1rem; }
    </style>
    <header>
      <svg width="54" height="36" viewBox="0 0 54 36" aria-hidden="true">
        <g fill="none" stroke="#7cf6c6" stroke-width="1.5">
          <rect x="1" y="1" width="52" height="34" rx="2" fill="#1a654e"/>
          <path d="M27 1v34M1 9h9v18H1M53 9h-9v18h9"/><circle cx="27" cy="18" r="6"/>
        </g>
        <circle cx="27" cy="18" r="2" fill="#ffda60"/>
      </svg>
      <strong>OpenSWOS · REALISTIC</strong>
    </header>
    <h1 id="matchTitle">Amistoso 11 × 11</h1>
    <p>Escolha a pasta <code>assets</code> criada pelo OpenSWOS Setup com sua cópia do SWOS 96/97.
       No menu do jogo, entre em <b>Friendly</b> e escolha os dois times.</p>
    <small>Mire com o analógico ou as setas. Segure A (Ctrl no teclado) e solte para passar.
      Chute com B (X no teclado). Em Options → Settings → Gameplay, ajuste a força em
      Realistic Pass Power e a assistência em Realistic Pass Assist. Para ocultar a linha de mira,
      selecione OFF em Options → Settings → Display → Realistic Pass Line.</small>
    <details>
      <summary>Como pedir apoio no ataque</summary>
      <small>Toque em LB (Z) para pedir uma infiltração ou em RB (V) para chamar um companheiro
      para perto. Para fazer uma tabela, segure LB (Z) e passe com A (Ctrl). Quem fez o passe
      corre para receber de volta.</small>
    </details>
    <details>
      <summary>Como defender</summary>
      <small>Use o analógico esquerdo ou as setas. Segure LT (C) para conter e RT (Shift) para correr.
      Use A (Ctrl) para o bote e B (X) para o carrinho. Troque com LB (Z) ou aponte o analógico
      direito (I J K L). Segure RB (V) para pedir pressão e Y (G) para chamar o goleiro.
      A tecla R abre o replay.</small>
    </details>
    <input type="file" webkitdirectory multiple hidden>
    <button type="button">Escolher pasta assets</button>
    <small>Os arquivos ficam neste navegador. Nada é enviado ao servidor.</small>
    <div role="status"></div>
    <details>
      <summary>Onde encontro essa pasta?</summary>
      <small>Windows — Documentos → SWOS → assets<br>
      Linux — <code>~/.swos/assets</code><br>
      macOS — <code>~/Library/Application Support/SWOS/assets</code></small>
      <small>Se a pasta ainda não existe, execute o OpenSWOS Setup no computador que tem o jogo.
      Depois, use a opção <b>Show the assets folder</b>.</small>
    </details>
    <small id="matchDownload"></small>`;
  const input = dialog.querySelector('input');
  const button = dialog.querySelector('button');
  const status = dialog.querySelector('[role=status]');
  const offline = dialog.querySelector('#matchDownload');
  if (location.protocol !== 'file:') {
    offline.innerHTML = '<a href="index.html" download="OpenSWOS-Realistic.html">Baixar para jogar offline</a>';
  }
  dialog.addEventListener('cancel', function (event) { event.preventDefault(); });
  document.body.appendChild(dialog);
  dialog.showModal();

  // Only read files belonging to the first-level setup directories. Ignore
  // saves, executables, mods and settings even if a whole installation is chosen.
  function matchPath(file) {
    const parts = file.webkitRelativePath.split('/').slice(1);
    const leaf = parts.pop();
    const dir = parts.join('/').toLowerCase();
    if (!leaf || !file.size || !/^[^/\\:]+\.[a-z0-9]+$/i.test(leaf)) return '';
    if (dir === 'data_json/teams' && /\.json$/i.test(leaf)) return dir + '/' + leaf;
    if ((dir === 'data' && /^(team\.\d{3}|poolplyr\.dat|\w+\.tmd)$/i.test(leaf)) ||
        (/^(grafs|grafs_aga)$/.test(dir) && /\.(raw|map)$/i.test(leaf)) ||
        (dir === 'sound' && /\.(ins|sng|in1|in2|wav)$/i.test(leaf)))
      return dir + '/' + leaf.toUpperCase();
    return '';
  }
  button.addEventListener('click', function () { input.click(); });
  input.addEventListener('change', async function () {
    const files = new Map();
    for (const file of input.files) {
      const path = matchPath(file);
      if (path) files.set(path, file);
    }
    input.value = '';
    const missing = ['SWCPICH1.MAP', 'MENUS.RAW', 'CJCTEAM1.RAW'].filter(
      name => !files.has('grafs/' + name) && !files.has('grafs_aga/' + name));
    if (!files.has('data/TEAM.000')) missing.push('data/TEAM.000');
    if (missing.length) {
      status.textContent = 'Pasta incompleta. Não encontrei ' + missing.join(', ') +
                           '. Escolha a pasta assets inteira do OpenSWOS Setup.';
      return;
    }
    button.disabled = true;
    const loaded = [];
    try {
      for (const [path, file] of files) {
        status.textContent = 'Lendo arquivos… ' + loaded.length + ' / ' + files.size;
        const bytes = new Uint8Array(await file.arrayBuffer());
        FS.mkdirTree('/' + path.substring(0, path.lastIndexOf('/')));
        FS.writeFile('/' + path, bytes);
        loaded.push(path);
      }
    } catch (err) {
      for (const path of loaded) FS.unlink('/' + path);
      status.textContent = 'Falha ao ler a pasta. Confira se os arquivos estão disponíveis neste computador.';
      button.disabled = false;
      return;
    }
    dialog.close();
    dialog.remove();
    Module['canvas'].focus();
    removeRunDependency('match-assets');
  });
});
