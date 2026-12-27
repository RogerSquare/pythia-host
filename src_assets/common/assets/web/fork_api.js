// Fork: small helpers for the host policy / session API (see FORK.md).

async function json(path, body) {
  const opts = { credentials: 'include' }
  if (body !== undefined) {
    opts.method = 'POST'
    opts.headers = { 'Content-Type': 'application/json' }
    opts.body = JSON.stringify(body)
  }
  const r = await fetch(path, opts)
  if (!r.ok) throw new Error(`${path}: HTTP ${r.status}`)
  return r.json()
}

export const getSession = () => json('./api/session')
export const getClients = () => json('./api/clients/list')

/**
 * Change the desk monitor / audio. While something runs it applies to that session now and is
 * remembered for its device; when idle it sets the defaults for the next stream.
 */
export const setPolicy = (live, change) => json(live ? './api/session/host-policy' : './api/host-policy', change)

/** Per-device override: each is 'inherit' or a value (touch_scale: 'off' or '150'). */
export const setClientPolicy = (uuid, display, muteWavelink, touchScale = 'inherit') =>
  json('./api/clients/host-policy', { uuid, display, mute_wavelink: muteWavelink, touch_scale: touchScale })

export const pair = (pin, name) => json('./api/pin', { pin, name })

/** VR: the settings, each game's hand hold, where the session is and what the PC has. */
export const getVr = () => json('./api/vr')
/** Any of kit, address, glove, grip. Answers with the whole picture again. */
export const setVr = (change) => json('./api/vr/settings', change)
/** { key, right, left } to set a hold, or { key, remove: true } to take a game's own away. */
export const setVrHold = (hold) => json('./api/vr/hold', hold)
export const endVr = () => json('./api/vr/stop', {})
export const endStream = () => json('./api/apps/close', {})

/** As json(), but a refusal carries the host's own words (its "error"), for showing to a person. */
async function said(path, body) {
  const opts = { credentials: 'include' }
  if (body !== undefined) {
    opts.method = 'POST'
    opts.headers = { 'Content-Type': 'application/json' }
    opts.body = JSON.stringify(body)
  }
  const r = await fetch(path, opts)
  let tree = null
  try { tree = await r.json() } catch (e) { /* not JSON: said below */ }
  if (!r.ok || !tree || tree.status === false) throw new Error((tree && tree.error) || `${path}: HTTP ${r.status}`)
  return tree
}

/** Places: what this PC offers paired devices, its folder, and how many stand in "Removed". */
export const getPlaces = () => said('./api/places')
/**
 * The SteamVR Home environments on Steam's Workshop, as the PC's companion app last fetched
 * them, with which are on this PC. `waiting` while the companion app has yet to hand it over.
 */
export const getPlacesCatalog = () => said('./api/places/catalog')
/** Asks the companion app to fetch the catalog from Steam again. */
export const refreshPlacesCatalog = () => said('./api/places/catalog/refresh', {})
export const renamePlace = (id, name) => said('./api/places/rename', { id, name })
/** Moves the place's files to "Removed" in the places folder. Nothing is deleted. */
export const removePlace = (id) => said('./api/places/remove', { id })
/**
 * Adds a place from a picture (part "picture"), or a place's small picture (part "card").
 * `progress` is told the share sent, 0 to 1. Answers with the places again.
 */
export function addPlace(name, ending, part, blob, progress) {
  return new Promise((done, fail) => {
    const xhr = new XMLHttpRequest()
    xhr.open('POST', `./api/places/add?name=${encodeURIComponent(name)}&ending=${encodeURIComponent(ending)}&part=${encodeURIComponent(part)}`)
    xhr.withCredentials = true
    xhr.setRequestHeader('Content-Type', 'application/octet-stream')
    if (progress) xhr.upload.onprogress = (e) => { if (e.lengthComputable) progress(e.loaded / e.total) }
    xhr.onerror = () => fail(new Error('The picture did not reach the PC.'))
    xhr.onload = () => {
      let tree = null
      try { tree = JSON.parse(xhr.responseText) } catch (e) { /* said below */ }
      if (xhr.status < 200 || xhr.status >= 300 || !tree || tree.status === false) fail(new Error((tree && tree.error) || `HTTP ${xhr.status}`))
      else done(tree)
    }
    xhr.send(blob)
  })
}

const CODEC_LABEL = { 'H.264': 'H.264', HEVC: 'HEVC', AV1: 'AV1' }

/** "1280×720 · 60 fps · HEVC · 10 Mbps · 12 min" */
export function describeStream(s, now = Date.now()) {
  const mins = Math.floor((now - s.started_at_ms) / 60000)
  const dur = mins < 1 ? 'just now' : mins < 60 ? `${mins} min` : `${Math.floor(mins / 60)} h ${mins % 60} min`
  const rate = s.bitrate_kbps >= 1000 ? `${(s.bitrate_kbps / 1000).toFixed(s.bitrate_kbps % 1000 ? 1 : 0)} Mbps` : `${s.bitrate_kbps} kbps`
  return [`${s.width}×${s.height}`, `${s.fps} fps`, (CODEC_LABEL[s.codec] || s.codec) + (s.hdr ? ' HDR' : ''), rate, dur].join(' · ')
}
