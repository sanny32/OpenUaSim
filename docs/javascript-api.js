const menu = document.getElementById("api-menu");
const browse = document.getElementById("browse");
const search = menu.querySelector("input");
const mobile = matchMedia("(max-width: 800px)");
const entries = Array.from(menu.querySelectorAll("a"), link => ({
  link,
  target: document.getElementById(link.hash.slice(1)),
  group: link.closest(".group")
}));

function showMenu(open) {
  browse.hidden = !mobile.matches;
  menu.hidden = mobile.matches && !open;
  browse.setAttribute("aria-expanded", String(!menu.hidden));
}

function filterMenu() {
  const query = search.value.trim().toLowerCase();
  for (const { link, group } of entries) {
    const text = group.querySelector("h2").textContent + " " + link.textContent;
    link.hidden = !text.toLowerCase().includes(query);
  }
  for (const group of menu.querySelectorAll(".group")) {
    group.hidden = !group.querySelector("a:not([hidden])");
  }
  menu.querySelector('[role="status"]').hidden = entries.some(entry => !entry.link.hidden);
}

let current;
function highlight(entry) {
  if (current === entry) return;
  if (current) current.link.removeAttribute("aria-current");
  current = entry;
  current.link.setAttribute("aria-current", "location");
}

function followScroll() {
  if (mobile.matches && !menu.hidden) return;
  const bottom = scrollY + innerHeight >= document.documentElement.scrollHeight - 1;
  if (bottom && current?.target.matches(":target") && current.target.getBoundingClientRect().top > 93) return;
  let active = entries[0];
  for (const entry of entries) {
    if (entry.target.getBoundingClientRect().top > 93) break;
    active = entry;
  }
  highlight(bottom ? entries[entries.length - 1] : active);
}

function followHash() {
  const entry = entries.find(item => item.link.hash === location.hash);
  if (entry) highlight(entry);
  else followScroll();
}

async function copyExample(button, code) {
  try {
    await navigator.clipboard.writeText(code.textContent);
    button.textContent = "Copied";
  } catch {
    window.getSelection().selectAllChildren(code);
    button.textContent = /Mac/.test(navigator.platform) ? "Press ⌘C" : "Press Ctrl+C";
  }
  setTimeout(() => { button.textContent = "Copy"; }, 2000);
}

for (const figure of document.querySelectorAll("figure")) {
  const button = document.createElement("button");
  button.className = "btn-ghost";
  button.textContent = "Copy";
  button.setAttribute("aria-live", "polite");
  button.addEventListener("click", () => copyExample(button, figure.querySelector("code")));
  figure.querySelector("figcaption").append(button);
}

search.hidden = false;
search.addEventListener("input", filterMenu);
search.addEventListener("keydown", event => {
  if (event.key === "Enter") menu.querySelector("a:not([hidden])")?.click();
});
browse.addEventListener("click", () => showMenu(menu.hidden));
menu.addEventListener("click", event => {
  if (event.target.closest("a") && mobile.matches) showMenu(false);
});
mobile.addEventListener("change", () => showMenu(false));
window.addEventListener("hashchange", followHash);
window.addEventListener("scroll", followScroll, { passive: true });
window.addEventListener("resize", followScroll);
showMenu(false);
followHash();
