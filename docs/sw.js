// Guarda a página no aparelho para ela abrir mesmo sem internet.
// Com internet, sempre confere se há versão mais nova; sem internet, ou se a rede demorar demais, usa a cópia guardada.
// O armazenamento é dividido com os outros projetos do mesmo usuario.github.io: por isso o nome próprio, e a limpeza só
// apaga cópias antigas DESTE projeto.
const PREFIX = "led-ble-";
const CACHE = PREFIX + "v2";
const PAGE = "./";
const SLOW_MS = 4000;                    // espera máxima pela rede quando já existe uma cópia guardada

self.addEventListener("install", e => {
  e.waitUntil(caches.open(CACHE).then(c => c.add(new Request(PAGE, {cache:"reload"}))).then(() => self.skipWaiting()));
});
self.addEventListener("activate", e => {
  e.waitUntil(caches.keys()
    .then(ks => Promise.all(ks.filter(k => k.startsWith(PREFIX) && k !== CACHE).map(k => caches.delete(k))))
    .then(() => self.clients.claim()));
});

async function openPage(e){
  const cache = await caches.open(CACHE);
  const saved = await cache.match(PAGE);
  const net = fetch(e.request.url, {cache:"no-cache"}).then(r => {   // no-cache: confere com o servidor em vez de usar a cópia do navegador
    if(!r.ok) throw new Error("HTTP " + r.status);
    return cache.put(PAGE, r.clone()).then(() => r);
  });
  if(!saved) return net;
  e.waitUntil(net.catch(() => {}));                    // se a rede for lenta, a versão nova ainda é guardada para a próxima vez
  const slow = new Promise(res => setTimeout(res, SLOW_MS, saved));
  return Promise.race([net, slow]).catch(() => saved);
}
self.addEventListener("fetch", e => {
  const root = new URL(self.registration.scope).pathname, path = new URL(e.request.url).pathname;
  if(e.request.mode !== "navigate" || (path !== root && path !== root + "index.html")) return;   // só a página de controle
  e.respondWith(openPage(e));
});
