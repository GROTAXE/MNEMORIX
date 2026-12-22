'use strict';

const $ = id => document.getElementById(id);
const audio = $('audio');
const api = '/mmx/api/v1/';
const libraries = { music: [], memories: [] };
const loaded = { music: false, memories: false };
const capped = { music: false, memories: false };
let permissions = {};
let tab = 'music';
let folder = '';
let current = null;
let queue = [];
let order = [];
let shuffle = false;
let repeat = false;
let loadSequence = 0;
let analyser = null;
let context = null;
let inputNode = null;
let spectrumFrame = 0;
let positionFrame = 0;

const bars = Array.from({ length: 42 }, (_, index) => {
  const bar = document.createElement('i');
  bar.style.setProperty('--level', (12 + (index * 53 + index * index * 7) % 80) + '%');
  bar.style.setProperty('--delay', (-.052 * index) + 's');
  $('meters').append(bar);
  return bar;
});
$('meters').classList.add('decorative');
$('endpoint').textContent = location.host;

function time(seconds) {
  if (!Number.isFinite(seconds)) return '–:–';
  seconds = Math.max(0, Math.floor(seconds));
  const tail = String(seconds % 60).padStart(2, '0');
  return Math.floor(seconds / 60) + ':' + tail;
}

async function request(path, options) {
  const response = await fetch(api + path, { cache: 'no-store', ...options });
  if (!response.ok) {
    const error = new Error(await response.text());
    error.code = response.status;
    throw error;
  }
  return response;
}

function status(online) {
  $('connection').textContent = online ? 'Local connection' : 'Connection lost';
  $('connection').classList.toggle('online', online);
}

async function loadStatus() {
  const previous = permissions;
  try {
    permissions = await (await request('status')).json();
    status(true);
    for (const name of ['music', 'memories']) {
      if (previous[name] && !permissions[name]) {
        libraries[name] = [];
        loaded[name] = false;
        queue = queue.filter(track => track.library !== name);
        order = order.filter(track => track.library !== name);
        if (current?.library === name) clearPlayer();
      }
    }
    $('download').hidden = !current || !permissions.downloads;
    return true;
  } catch {
    status(false);
    return false;
  }
}

function updateTabs() {
  for (const name of ['music', 'memories', 'queue']) {
    $(name).setAttribute('aria-pressed', tab === name);
  }
  $('queue-size').textContent = queue.length;
}

async function openLibrary(name) {
  const seq = ++loadSequence;
  tab = name;
  folder = '';
  $('search').value = '';
  $('category').value = '';
  updateTabs();
  $('access').hidden = true;
  $('filters').hidden = true;
  $('tracks').replaceChildren();
  $('library-status').textContent = '';
  if (name === 'queue') {
    render();
    return;
  }
  if (!permissions[name]) {
    const disabled = name === 'memories' && !permissions.voiceAvailable;
    $('access').hidden = disabled;
    const label = name === 'music' ? 'Music Library' : 'Voice Memories';
    $('access-heading').textContent = 'Unlock ' + label;
    $('access-note').textContent = 'Find the ' + (name === 'music' ? 'Music' : 'Voice') +
      ' access code on the Cardputer under MMX Settings → Connection Information.';
    $('library-status').textContent = disabled ? 'Voice sharing is turned off on the Cardputer.' : '';
    return;
  }
  if (!loaded[name]) {
    $('library-status').textContent = 'Reading from microSD…';
    try {
      let offset = 0;
      const tracks = [];
      while (offset >= 0 && tracks.length < 96) {
        const page = await (await request(name + '?offset=' + offset)).json();
        if (seq !== loadSequence) return;
        for (const track of page.items) tracks.push({ ...track, library: name });
        capped[name] = page.limited;
        if (page.next <= offset && page.next !== -1) break;
        offset = page.next;
      }
      libraries[name] = tracks;
      loaded[name] = true;
    } catch (error) {
      if (seq !== loadSequence) return;
      if (error.code === 401 || error.code === 403) {
        await loadStatus();
        if (seq === loadSequence && !permissions[name]) openLibrary(name);
        return;
      }
      $('library-status').textContent = error.code ? error.message : 'Reconnect to Cardputer Wi-Fi and reload.';
      return;
    }
  }
  $('filters').hidden = false;
  $('category-wrap').hidden = name !== 'memories';
  $('sort').value = name === 'memories' ? 'date' : 'title';
  $('category').replaceChildren(new Option('All categories', ''));
  for (const category of [...new Set(libraries.memories.map(track => track.category).filter(Boolean))].sort()) {
    $('category').add(new Option(category, category));
  }
  render();
}

function element(tag, style, text) {
  const node = document.createElement(tag);
  node.className = style;
  if (text !== undefined) node.textContent = text;
  return node;
}

function row(title, details, icon, length, action, selected) {
  const listItem = element('li', 'track-row');
  const button = element('button', 'primary' + (selected ? ' current' : ''));
  button.type = 'button';
  const mark = element('span', 'mark', icon);
  mark.setAttribute('aria-hidden', 'true');
  const summary = element('span', 'summary');
  summary.append(element('strong', 'name', title));
  if (details) summary.append(element('span', 'caption', details));
  button.append(mark, summary);
  if (length) button.append(element('span', 'length', length));
  button.addEventListener('click', action);
  listItem.append(button);
  return listItem;
}

function trackRow(track, tracks) {
  const details = track.library === 'music'
    ? [track.artist, track.album, track.format?.toUpperCase()].filter(Boolean)
    : [track.date ? track.date.slice(0, 10) : 'Date unknown', track.timeQuality, track.category, track.quality, track.note].filter(Boolean);
  const item = row(track.title || 'Untitled', details.join(' · '), track.library === 'music' ? '♫' : '●',
    track.duration ? time(track.duration) : '', () => {
      order = tracks.slice();
      select(track, true);
    }, current?.id === track.id);
  const queued = queue.some(entry => entry.id === track.id);
  const action = element('button', 'queue-action', queued ? '−' : '+');
  action.type = 'button';
  action.setAttribute('aria-label', queued ? 'Remove from queue' : 'Add to queue');
  action.addEventListener('click', () => {
    if (queued) queue = queue.filter(entry => entry.id !== track.id);
    else queue.push(track);
    render();
  });
  item.append(action);
  return item;
}

function browseFolder(path) {
  folder = path;
  $('search').value = '';
  render();
}

function render() {
  updateTabs();
  const list = $('tracks');
  list.replaceChildren();
  const crumbs = $('crumbs');
  crumbs.replaceChildren();
  if (tab === 'queue') {
    $('library-status').textContent = queue.length ? '' : 'Add tracks to make a queue.';
    for (const track of queue) list.append(trackRow(track, queue));
    return;
  }
  if (!loaded[tab]) return;
  const filter = $('search').value.trim().toLocaleLowerCase();
  const category = $('category').value;
  const tracks = libraries[tab];
  let visible = tracks;
  if (tab === 'music') {
    let path = '';
    for (const [index, name] of ['Music', ...folder.split('/').filter(Boolean)].entries()) {
      if (index) path += (path ? '/' : '') + name;
      const target = path;
      const step = element('button', '', name);
      step.type = 'button';
      step.addEventListener('click', () => browseFolder(target));
      crumbs.append(step);
    }
    const prefix = folder ? folder + '/' : '';
    if (!filter) {
      const folders = new Set(tracks
        .filter(track => track.folder.startsWith(prefix) && track.folder !== folder)
        .map(track => track.folder.slice(prefix.length).split('/')[0])
        .filter(Boolean));
      for (const entry of [...folders].sort()) {
        list.append(row(entry, 'Folder', '▰', '', () => browseFolder(prefix + entry), false));
      }
      visible = tracks.filter(track => track.folder === folder);
    } else visible = tracks.filter(track => !folder || track.folder === folder || track.folder.startsWith(prefix));
  } else if (category) visible = tracks.filter(track => track.category === category);
  if (filter) visible = visible.filter(track =>
    [track.title, track.artist, track.album, track.category, track.note].filter(Boolean).join(' ').toLocaleLowerCase().includes(filter));
  const sort = $('sort').value;
  visible = visible.slice().sort((a, b) => sort === 'duration'
    ? (b.duration || 0) - (a.duration || 0)
    : sort === 'date'
      ? (b.date || '').localeCompare(a.date || '')
      : (a[sort] || a.title || '').localeCompare(b[sort] || b.title || ''));
  for (const track of visible) list.append(trackRow(track, visible));
  $('library-status').textContent = list.childElementCount
    ? (capped[tab] ? 'Showing the tracks indexed by this Cardputer.' : '')
    : (filter ? 'No matching tracks.' : tab === 'music' ? 'This folder is empty.' : 'No completed shared voice notes.');
}

function clearPlayer() {
  audio.pause();
  audio.removeAttribute('src');
  audio.load();
  current = null;
  $('track-title').textContent = 'Select a track';
  $('track-detail').textContent = 'Music and voice notes from your Cardputer';
  $('cover').hidden = true;
  $('download').hidden = true;
  controls();
}

function controls() {
  for (const id of ['play', 'prev', 'next', 'shuffle', 'repeat']) $(id).disabled = !current;
  $('seek').disabled = !current || !Number.isFinite(audio.duration) || audio.duration <= 0;
  $('play').textContent = audio.paused ? '▶' : 'Ⅱ';
  $('play').setAttribute('aria-label', audio.paused ? 'Play' : 'Pause');
}

function select(track, play) {
  if (!track) return;
  current = track;
  $('track-title').textContent = track.title || 'Untitled';
  $('track-detail').textContent =
    [track.artist, track.album, track.category, track.quality].filter(Boolean).join(' · ') || (track.library === 'music' ? 'Music Library' : 'Voice Memories');
  $('cover').hidden = !track.cover;
  if (track.cover) $('cover').src = api + 'cover/' + track.id;
  else $('cover').removeAttribute('src');
  $('download').hidden = !permissions.downloads;
  $('download').href = api + 'media/' + track.id + '?download=1';
  audio.src = api + 'media/' + track.id;
  $('playback-state').textContent = 'Loading';
  controls();
  progress();
  render();
  if ('mediaSession' in navigator && typeof MediaMetadata === 'function') {
    navigator.mediaSession.metadata = new MediaMetadata({ title: track.title, artist: track.artist || 'MMX Player', album: track.album || '' });
  }
  if (play) playAudio();
}

async function playAudio() {
  try {
    if (context?.state === 'suspended') await context.resume();
    await audio.play();
  } catch {
    $('playback-state').textContent = 'Tap Play to try again';
  }
}

function advance(direction, ended = false) {
  const tracks = queue.length ? queue : order;
  if (!tracks.length) return;
  if (ended && repeat && current) { audio.currentTime = 0; playAudio(); return; }
  let index = tracks.findIndex(track => track.id === current?.id);
  if (shuffle && direction > 0 && tracks.length > 1) {
    const candidates = tracks.filter(track => track.id !== current?.id);
    select(candidates[Math.floor(Math.random() * candidates.length)], true);
    return;
  }
  if (index < 0) index = direction > 0 ? -1 : 0;
  const next = index + direction;
  if (ended && next >= tracks.length) return;
  select(tracks[(next + tracks.length) % tracks.length], true);
}

function progress() {
  const duration = Number.isFinite(audio.duration) ? audio.duration : current?.duration || 0;
  const ratio = duration ? Math.min(1, audio.currentTime / duration) : 0;
  $('elapsed').textContent = time(audio.currentTime);
  $('total').textContent = duration ? time(duration) : '–:–';
  if (!$('seek').matches(':active')) $('seek').value = Math.round(ratio * 1000);
  $('seek').setAttribute('aria-valuetext', time(audio.currentTime) + ' of ' + time(duration));
  if (!analyser) bars.forEach((bar, i) => bar.classList.toggle('played', i < ratio * bars.length));
}

function playbackMotion() {
  cancelAnimationFrame(positionFrame);
  progress();
  if (!audio.paused && !audio.ended) positionFrame = requestAnimationFrame(playbackMotion);
}

function renderSpectrum() {
  if (!analyser || audio.paused || audio.ended) return;
  const values = new Uint8Array(analyser.frequencyBinCount);
  let last = 0;
  function paint(now) {
    if (!analyser || audio.paused || audio.ended) return;
    if (now - last >= 42) {
      analyser.getByteFrequencyData(values);
      bars.forEach((bar, index) => {
        const bin = Math.floor(index * values.length / bars.length * .62);
        bar.style.height = (4 + values[bin] * .37) + '%';
        bar.classList.toggle('played', values[bin] > 4);
      });
      last = now;
    }
    spectrumFrame = requestAnimationFrame(paint);
  }
  cancelAnimationFrame(spectrumFrame);
  spectrumFrame = requestAnimationFrame(paint);
}

$('access').addEventListener('submit', async event => {
  event.preventDefault();
  const code = $('code').value.trim().toLowerCase();
  $('code').value = '';
  if (!/^[0-9a-f]{12}$/.test(code)) { $('library-status').textContent = 'Enter the 12-character access code.'; return; }
  try {
    await request('session', { method: 'POST', headers: { 'Content-Type': 'text/plain' }, body: code });
    await loadStatus();
    openLibrary(tab);
  } catch (error) {
    $('library-status').textContent = error.code ? error.message : 'Could not reach the Cardputer.';
  }
});
for (const name of ['music', 'memories', 'queue']) $(name).addEventListener('click', () => openLibrary(name));
$('search').addEventListener('input', render);
$('sort').addEventListener('change', render);
$('category').addEventListener('change', render);
$('play').addEventListener('click', () => audio.paused ? playAudio() : audio.pause());
$('prev').addEventListener('click', () => advance(-1));
$('next').addEventListener('click', () => advance(1));
$('shuffle').addEventListener('click', () => {
  shuffle = !shuffle;
  $('shuffle').setAttribute('aria-pressed', shuffle);
});
$('repeat').addEventListener('click', () => {
  repeat = !repeat;
  $('repeat').setAttribute('aria-pressed', repeat);
});
$('seek').addEventListener('change', () => {
  if (Number.isFinite(audio.duration)) audio.currentTime = +$('seek').value / 1000 * audio.duration;
});
audio.addEventListener('playing', () => {
  $('deck').classList.add('playing');
  $('playback-state').textContent = 'Playing';
  controls();
  renderSpectrum();
  playbackMotion();
});
for (const event of ['pause', 'waiting', 'stalled', 'ended']) audio.addEventListener(event, () => {
  $('deck').classList.remove('playing');
  cancelAnimationFrame(positionFrame);
  $('playback-state').textContent = event === 'pause' ? 'Paused' : event === 'ended' ? 'Finished' : 'Buffering';
  controls();
  progress();
  if (event === 'ended') advance(1, true);
});
for (const name of ['loadedmetadata', 'durationchange', 'timeupdate', 'seeked']) audio.addEventListener(name, () => { controls(); progress(); });
audio.addEventListener('error', () => {
  if (!current) return;
  $('playback-state').textContent = 'Playback unavailable';
  $('library-status').textContent = 'Check the connection and audio format. Try WAV or MP3.';
  loadStatus();
});
$('cover').addEventListener('error', () => { $('cover').hidden = true; });

const AudioEngine = window.AudioContext || window.webkitAudioContext;
$('spectrum').hidden = !AudioEngine || matchMedia('(prefers-reduced-motion: reduce)').matches;
$('spectrum').addEventListener('click', async () => {
  try {
    if (!context) context = new AudioEngine();
    await context.resume();
    if (!inputNode) {
      inputNode = context.createMediaElementSource(audio);
      inputNode.connect(context.destination);
    }
    if (analyser) {
      inputNode.disconnect(analyser);
      analyser = null;
      cancelAnimationFrame(spectrumFrame);
      bars.forEach(bar => { bar.style.height = ''; });
    } else {
      analyser = context.createAnalyser();
      analyser.fftSize = 256;
      inputNode.connect(analyser);
      renderSpectrum();
    }
    $('spectrum').setAttribute('aria-pressed', !!analyser);
    $('meters').classList.toggle('decorative', !analyser);
    progress();
  } catch {
    $('spectrum').hidden = true;
  }
});
if ('mediaSession' in navigator) {
  const actions = { play: playAudio, pause: () => audio.pause(), previoustrack: () => advance(-1), nexttrack: () => advance(1),
    seekto: action => { if (Number.isFinite(action.seekTime) && Number.isFinite(audio.duration)) audio.currentTime = action.seekTime; } };
  for (const [name, handler] of Object.entries(actions)) {
    try { navigator.mediaSession.setActionHandler(name, handler); } catch { /* Optional on this browser. */ }
  }
}
loadStatus().then(ready => ready ? openLibrary(tab) : ($('library-status').textContent = 'Join Cardputer Wi-Fi and reload this page.'));
setInterval(async () => {
  if (document.hidden) return;
  const previous = permissions[tab];
  if (await loadStatus() && tab !== 'queue' && previous !== permissions[tab]) openLibrary(tab);
}, 20000);
