const $ = (id) => document.getElementById(id);

function render(data) {
  $('hostname').textContent = data.hostname || 'local machine';
  $('kernel').textContent = `kernel ${data.kernel || 'unknown'}`;
  $('card-count').textContent = String(data.cardCount).padStart(2, '0');
  $('load').textContent = data.load.length ? data.load[0] : '—';
  $('updated').textContent = data.updated ? new Date(data.updated).toLocaleTimeString([], {hour: '2-digit', minute: '2-digit'}) : '—';
  $('device-state').textContent = data.cardCount ? `${data.cardCount} ONLINE` : 'NO DEVICES FOUND';
  $('gpu-list').innerHTML = data.cards.length ? data.cards.map((card, index) => `
    <article class="gpu-card" style="animation-delay:${index * 80}ms">
      <div class="gpu-title"><div class="gpu-icon">▦</div><div><h3>${card.vendor} graphics</h3><p>${card.name} · ${card.driver} driver · ${card.status}</p></div></div>
      <div class="data-block"><span class="data-label">VRAM USED</span><strong class="data-value">${card.memoryUsed || 'Not exposed'}</strong>${card.memoryPercent !== null ? `<div class="progress"><span style="width:${card.memoryPercent}%"></span></div>` : ''}</div>
      <div class="data-block"><span class="data-label">VRAM CAPACITY</span><strong class="data-value">${card.memoryTotal || 'Not exposed'}</strong><small>${card.pci ? card.pci.name : 'DRM device'}</small></div>
    </article>`).join('') : '<div class="empty">No DRM graphics adapters were found. Connect a GPU or check /sys/class/drm.</div>';
}

async function refresh() {
  $('refresh-status').textContent = 'READING…';
  try {
    const response = await fetch('/api/gpus', {cache: 'no-store'});
    if (!response.ok) throw new Error('request failed');
    render(await response.json());
    $('refresh-status').textContent = 'LIVE · 5s';
  } catch (error) {
    $('refresh-status').textContent = 'OFFLINE';
    $('device-state').textContent = 'SERVER UNAVAILABLE';
  }
}

refresh();
$('refresh').addEventListener('click', refresh);
setInterval(refresh, 5000);