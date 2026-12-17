const photo = document.querySelector('#photo');
const tabs = document.querySelectorAll('[data-photo]');
for (const tab of tabs) {
  tab.onclick = () => {
    for (const item of tabs) item.setAttribute('aria-pressed', String(item === tab));
    photo.src = `${tab.dataset.photo}.jpg`;
    photo.alt = tab.textContent;
  };
}
const language = document.querySelector('#language');
const strings = document.querySelectorAll('[data-en]');
for (const element of strings) element.dataset.zh = element.textContent;
language.onclick = () => {
  const english = document.documentElement.lang !== 'en';
  document.documentElement.lang = english ? 'en' : 'zh-CN';
  language.textContent = english ? '中文' : 'English';
  for (const element of strings) element.textContent = english ? element.dataset.en : element.dataset.zh;
  photo.alt = document.querySelector('[aria-pressed=true]').textContent;
};
const status = document.querySelector('#status');
try {
  await import('https://cdn.jsdelivr.net/npm/esp-web-tools@10.5.2/dist/web/install-button.js');
  await customElements.whenDefined('esp-web-install-button');
  document.querySelector('#install').disabled = false;
  status.hidden = true;
} catch {
  document.querySelector('esp-web-install-button').hidden = true;
  status.dataset.zh = '安装工具加载失败，请刷新或下载固件包。';
  status.dataset.en = 'Installer unavailable. Reload or download the ZIP.';
  status.textContent = document.documentElement.lang === 'en' ? status.dataset.en : status.dataset.zh;
}
