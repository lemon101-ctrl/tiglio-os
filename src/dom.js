// L'interfaccia della pagina per gli script: window, document, elementi, eventi,
// timer. Sta sopra le funzioni native __dom.* (src/js.c). SPDX-License-Identifier: MIT
(function () {
'use strict';
const D = __dom, G = globalThis, WORKER = G.__worker === true;
const wrappers = new Map();

function camelToKebab(s) { return s.replace(/[A-Z]/g, m => '-' + m.toLowerCase()); }
function kebabToCamel(s) { return s.replace(/-([a-z])/g, (_, c) => c.toUpperCase()); }

// ---------- eventi ----------
class Event {
    constructor(type, init) {
        init = init || {};
        this.type = String(type);
        this.bubbles = !!init.bubbles;
        this.cancelable = !!init.cancelable;
        this.defaultPrevented = false;
        this.target = null;
        this.currentTarget = null;
        this.timeStamp = D.now();
        this._stop = false;
        this.isTrusted = false;
    }
    preventDefault() { if (this.cancelable) this.defaultPrevented = true; }
    stopPropagation() { this._stop = true; }
    stopImmediatePropagation() { this._stop = true; this._stopNow = true; }
    composedPath() { const p = []; for (let n = this.target; n; n = n.parentNode) p.push(n); p.push(G); return p; }
}
class CustomEvent extends Event { constructor(t, i) { super(t, i); this.detail = i && i.detail !== undefined ? i.detail : null; } }
class MouseEvent extends Event { constructor(t, i) { super(t, i); i = i || {}; this.clientX = i.clientX || 0; this.clientY = i.clientY || 0; this.button = i.button || 0; } }
class KeyboardEvent extends Event { constructor(t, i) { super(t, i); i = i || {}; this.key = i.key || ''; this.code = i.code || ''; } }
class FocusEvent extends Event {}
class InputEvent extends Event {}

class EventTarget {
    addEventListener(type, fn, opt) {
        if (!fn) return;
        const l = this._listeners || (this._listeners = {});
        const list = l[type] || (l[type] = []);
        if (list.some(x => x.fn === fn)) return;
        list.push({ fn, once: !!(opt && opt.once) });
    }
    removeEventListener(type, fn) {
        const list = this._listeners && this._listeners[type];
        if (list) { const i = list.findIndex(x => x.fn === fn); if (i >= 0) list.splice(i, 1); }
    }
    dispatchEvent(ev) {
        if (!ev.target) ev.target = this;
        const path = [];
        for (let n = this; n; n = n.parentNode || (n === G.document ? G : null)) { path.push(n); if (n === G) break; }
        for (const n of path) {
            if (n !== this && !ev.bubbles) break;
            ev.currentTarget = n;
            fire(n, ev);
            if (ev._stop) break;
        }
        return !ev.defaultPrevented;
    }
}
function fire(n, ev) {
    const h = n['on' + ev.type];
    if (typeof h === 'function') call(h, n, ev, r => { if (r === false) ev.preventDefault(); });
    const list = n._listeners && n._listeners[ev.type];
    if (!list) return;
    for (const l of list.slice()) {
        if (l.once) n.removeEventListener(ev.type, l.fn);
        const f = typeof l.fn === 'function' ? l.fn : l.fn && l.fn.handleEvent && l.fn.handleEvent.bind(l.fn);
        if (f) call(f, n, ev);
        if (ev._stopNow) break;
    }
}
function call(f, self, arg, after) {
    try { const r = f.call(self, arg); if (after) after(r); }
    catch (e) { D.log('Errore: ' + e + (e && e.stack ? '\n' + e.stack : '')); }
}

// ---------- nodi ----------
function wrap(n) {
    if (!n) return null;
    let w = wrappers.get(n);
    if (w) return w;
    if (D.kind(n) === 3) w = new Text(n);
    else {
        const tag = D.tag(n);
        const C = tag === 'input' || tag === 'textarea' || tag === 'select' || tag === 'option' || tag === 'button' ? HTMLInputElement :
                  tag === 'form' ? HTMLFormElement : tag === 'a' ? HTMLAnchorElement :
                  tag === 'img' ? HTMLImageElement : tag === 'template' ? HTMLTemplateElement : tag === 'canvas' ? HTMLCanvasElement : HTMLElement;
        w = new C(n);
    }
    wrappers.set(n, w);
    return w;
}
function unwrap(x) { return x && x._n; }
function children(n) { const r = []; for (let c = D.first(n); c; c = D.next(c)) r.push(c); return r; }
function textOf(n) {
    if (D.kind(n) === 3) return D.text(n);
    let s = '';
    for (let c = D.first(n); c; c = D.next(c)) {
        const t = D.kind(c) === 1 ? D.tag(c) : '';
        if (t === 'script' || t === 'style') continue;
        s += textOf(c);
    }
    return s;
}
const VOID = new Set(['br', 'hr', 'img', 'input', 'meta', 'link', 'wbr', 'area', 'base', 'col', 'embed', 'source', 'track', 'param']);
function esc(s, attr) { s = s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;'); return attr ? s.replace(/"/g, '&quot;') : s; }
function htmlOf(n, outer) {
    if (D.kind(n) === 3) return esc(D.text(n));
    let inner = '';
    for (let c = D.first(n); c; c = D.next(c)) inner += htmlOf(c, true);
    if (!outer) return inner;
    const tag = D.tag(n);
    const at = D.attrs(n).map(([k, v]) => ' ' + k + (v !== '' ? '="' + esc(v, true) + '"' : '')).join('');
    return '<' + tag + at + '>' + (VOID.has(tag) ? '' : inner + '</' + tag + '>');
}
function toNodes(args) {
    return args.map(a => typeof a === 'string' ? G.document.createTextNode(a) : a);
}

class Node extends EventTarget {
    constructor(n) { super(); this._n = n; }
    get nodeType() { return D.kind(this._n); }
    get nodeName() { return this.nodeType === 3 ? '#text' : D.tag(this._n).toUpperCase(); }
    get parentNode() { const p = D.parent(this._n); return p ? wrap(p) : (this._n === 1 ? G.document : null); }
    get parentElement() { const p = D.parent(this._n); return p ? wrap(p) : null; }
    get firstChild() { return wrap(D.first(this._n)); }
    get lastChild() { return wrap(D.last(this._n)); }
    get nextSibling() { return wrap(D.next(this._n)); }
    get previousSibling() { return wrap(D.prev(this._n)); }
    get childNodes() { return children(this._n).map(wrap); }
    get ownerDocument() { return G.document; }
    get isConnected() { let n = this._n; while (n && n !== 1) n = D.parent(n); return n === 1; }
    get textContent() { return textOf(this._n); }
    set textContent(v) { D.setText(this._n, v == null ? '' : String(v)); }
    get nodeValue() { return this.nodeType === 3 ? D.text(this._n) : null; }
    hasChildNodes() { return !!D.first(this._n); }
    contains(o) { if (!o) return false; for (let n = o._n; n; n = D.parent(n)) if (n === this._n) return true; return false; }
    appendChild(c) { if (c instanceof DocumentFragment) { c.childNodes.forEach(x => this.appendChild(x)); return c; } D.insert(this._n, c._n, 0); return c; }
    insertBefore(c, ref) { if (c instanceof DocumentFragment) { c.childNodes.forEach(x => this.insertBefore(x, ref)); return c; } D.insert(this._n, c._n, ref ? ref._n : 0); return c; }
    removeChild(c) { D.remove(c._n); return c; }
    replaceChild(nw, old) { this.insertBefore(nw, old); D.remove(old._n); return old; }
    cloneNode(deep) {
        if (this.nodeType === 3) return G.document.createTextNode(this.textContent);
        const e = G.document.createElement(D.tag(this._n));
        for (const [k, v] of D.attrs(this._n)) D.setAttr(e._n, k, v);
        if (deep) for (const c of this.childNodes) e.appendChild(c.cloneNode(true));
        return e;
    }
    remove() { D.remove(this._n); }
    isSameNode(o) { return o === this; }
    compareDocumentPosition(o) { return this.contains(o) ? 20 : 2; }
    getRootNode() { return this.isConnected ? G.document : this; }
}
class Text extends Node {
    get data() { return D.text(this._n); }
    set data(v) { D.setText(this._n, String(v)); }
    get wholeText() { return this.data; }
    get length() { return this.data.length; }
}
class Comment extends Node {}
class DocumentFragment extends Node {
    constructor() { super(D.create('template')); }
    get childNodes() { return children(this._n).map(wrap); }
    querySelector(s) { return wrap(D.select(s, this._n, 1)[0]); }
    querySelectorAll(s) { return D.select(s, this._n).map(wrap); }
}

class ClassList {
    constructor(el) { this._el = el; }
    _get() { return (this._el.getAttribute('class') || '').split(/\s+/).filter(Boolean); }
    _set(l) { this._el.setAttribute('class', l.join(' ')); }
    get length() { return this._get().length; }
    get value() { return this._get().join(' '); }
    item(i) { return this._get()[i] || null; }
    contains(c) { return this._get().includes(c); }
    add(...c) { const l = this._get(); for (const x of c) if (!l.includes(x)) l.push(x); this._set(l); }
    remove(...c) { this._set(this._get().filter(x => !c.includes(x))); }
    toggle(c, force) { const has = this.contains(c), want = force === undefined ? !has : !!force; if (want !== has) want ? this.add(c) : this.remove(c); return want; }
    replace(a, b) { if (!this.contains(a)) return false; this._set(this._get().map(x => x === a ? b : x)); return true; }
    forEach(f) { this._get().forEach(f); }
    [Symbol.iterator]() { return this._get()[Symbol.iterator](); }
    toString() { return this.value; }
}

function styleProxy(el) {
    const read = () => {
        const o = {};
        for (const d of (el.getAttribute('style') || '').split(';')) {
            const i = d.indexOf(':');
            if (i > 0) o[d.slice(0, i).trim().toLowerCase()] = d.slice(i + 1).trim();
        }
        return o;
    };
    const write = o => {
        const s = Object.entries(o).filter(([, v]) => v !== '' && v != null).map(([k, v]) => k + ': ' + v).join('; ');
        D.setAttr(el._n, 'style', s || null);
    };
    const api = {
        setProperty(k, v) { const o = read(); o[k] = String(v); write(o); },
        removeProperty(k) { const o = read(); const v = o[k] || ''; delete o[k]; write(o); return v; },
        getPropertyValue(k) { return read()[k] || ''; },
    };
    return new Proxy(api, {
        get(t, k) {
            if (typeof k !== 'string') return undefined;
            if (k in api) return api[k];
            if (k === 'cssText') return el.getAttribute('style') || '';
            if (k === 'length') return Object.keys(read()).length;
            return read()[camelToKebab(k)] || '';
        },
        set(t, k, v) {
            if (k === 'cssText') { D.setAttr(el._n, 'style', String(v) || null); return true; }
            const o = read();
            o[camelToKebab(String(k))] = v == null ? '' : String(v);
            write(o);
            return true;
        },
    });
}

class Element extends Node {
    get tagName() { return D.tag(this._n).toUpperCase(); }
    get localName() { return D.tag(this._n); }
    get id() { return this.getAttribute('id') || ''; }
    set id(v) { this.setAttribute('id', v); }
    get className() { return this.getAttribute('class') || ''; }
    set className(v) { this.setAttribute('class', v); }
    get classList() { return new ClassList(this); }
    get style() { return styleProxy(this); }
    get dataset() {
        const el = this;
        return new Proxy({}, {
            get(t, k) { const v = typeof k === 'string' ? el.getAttribute('data-' + camelToKebab(k)) : null; return v === null ? undefined : v; },
            set(t, k, v) { el.setAttribute('data-' + camelToKebab(String(k)), v); return true; },
            has(t, k) { return el.hasAttribute('data-' + camelToKebab(String(k))); },
            ownKeys() { return D.attrs(el._n).filter(([k]) => k.startsWith('data-')).map(([k]) => kebabToCamel(k.slice(5))); },
            getOwnPropertyDescriptor(t, k) { const v = el.getAttribute('data-' + camelToKebab(String(k))); return v === null ? undefined : { value: v, enumerable: true, configurable: true }; },
        });
    }
    get attributes() { return D.attrs(this._n).map(([name, value]) => ({ name, value, nodeName: name, nodeValue: value })); }
    getAttribute(k) { return D.attr(this._n, String(k)); }
    setAttribute(k, v) { D.setAttr(this._n, String(k).toLowerCase(), String(v)); }
    removeAttribute(k) { D.setAttr(this._n, String(k), null); }
    hasAttribute(k) { return D.attr(this._n, String(k)) !== null; }
    toggleAttribute(k, f) { const h = this.hasAttribute(k), w = f === undefined ? !h : !!f; if (w) this.setAttribute(k, ''); else this.removeAttribute(k); return w; }
    getAttributeNames() { return D.attrs(this._n).map(([k]) => k); }
    get children() { return children(this._n).filter(c => D.kind(c) === 1).map(wrap); }
    get childElementCount() { return this.children.length; }
    get firstElementChild() { return this.children[0] || null; }
    get lastElementChild() { const c = this.children; return c[c.length - 1] || null; }
    get nextElementSibling() { let n = D.next(this._n); while (n && D.kind(n) !== 1) n = D.next(n); return wrap(n); }
    get previousElementSibling() { let n = D.prev(this._n); while (n && D.kind(n) !== 1) n = D.prev(n); return wrap(n); }
    get innerHTML() { return htmlOf(this._n, false); }
    set innerHTML(v) { D.setHTML(this._n, String(v)); }
    get outerHTML() { return htmlOf(this._n, true); }
    set outerHTML(v) { const t = G.document.createElement('div'); t.innerHTML = v; const p = this.parentNode; for (const c of t.childNodes) p.insertBefore(c, this); this.remove(); }
    get innerText() { return this.textContent; }
    set innerText(v) { this.textContent = v; }
    get hidden() { return this.hasAttribute('hidden'); }
    set hidden(v) { this.toggleAttribute('hidden', !!v); }
    get tabIndex() { return +(this.getAttribute('tabindex') || -1); }
    set tabIndex(v) { this.setAttribute('tabindex', v); }
    querySelector(s) { return wrap(D.select(s, this._n, 1)[0]); }
    querySelectorAll(s) { return D.select(s, this._n).map(wrap); }
    getElementsByTagName(t) { return D.select(t === '*' ? '*' : t, this._n).map(wrap); }
    getElementsByClassName(c) { return D.select(c.trim().split(/\s+/).map(x => '.' + x).join(''), this._n).map(wrap); }
    matches(s) { return D.select(s, 0).includes(this._n); }
    closest(s) { const all = D.select(s, 0); for (let n = this._n; n; n = D.parent(n)) if (all.includes(n)) return wrap(n); return null; }
    append(...a) { for (const n of toNodes(a)) this.appendChild(n); }
    prepend(...a) { const f = this.firstChild; for (const n of toNodes(a)) this.insertBefore(n, f); }
    before(...a) { const p = this.parentNode; if (p) for (const n of toNodes(a)) p.insertBefore(n, this); }
    after(...a) { const p = this.parentNode, nx = this.nextSibling; if (p) for (const n of toNodes(a)) p.insertBefore(n, nx); }
    replaceWith(...a) { this.before(...a); this.remove(); }
    replaceChildren(...a) { while (this.firstChild) this.firstChild.remove(); this.append(...a); }
    insertAdjacentHTML(pos, html) {
        const t = G.document.createElement('div');
        t.innerHTML = html;
        const nodes = t.childNodes;
        pos = String(pos).toLowerCase();
        if (pos === 'beforebegin') this.before(...nodes);
        else if (pos === 'afterbegin') this.prepend(...nodes);
        else if (pos === 'beforeend') this.append(...nodes);
        else if (pos === 'afterend') this.after(...nodes);
    }
    insertAdjacentElement(pos, el) { pos = String(pos).toLowerCase(); if (pos === 'beforebegin') this.before(el); else if (pos === 'afterbegin') this.prepend(el); else if (pos === 'afterend') this.after(el); else this.append(el); return el; }
    insertAdjacentText(pos, s) { this.insertAdjacentElement(pos, G.document.createTextNode(s)); }
    getBoundingClientRect() {
        const [x, y, w, h] = D.rect(this._n), sy = G.scrollY || 0;
        return { x, y: y - sy, left: x, top: y - sy, width: w, height: h, right: x + w, bottom: y - sy + h, toJSON() { return this; } };
    }
    getClientRects() { return [this.getBoundingClientRect()]; }
    get offsetWidth() { return D.rect(this._n)[2]; }
    get offsetHeight() { return D.rect(this._n)[3]; }
    get offsetLeft() { return D.rect(this._n)[0]; }
    get offsetTop() { return D.rect(this._n)[1]; }
    get clientWidth() { return this.offsetWidth; }
    get clientHeight() { return this.offsetHeight; }
    get scrollWidth() { return this.offsetWidth; }
    get scrollHeight() { return this.offsetHeight; }
    get offsetParent() { return this.parentElement; }
    scrollIntoView() {}
    scrollTo() {}
    focus() {}
    blur() {}
    click() { this.dispatchEvent(new MouseEvent('click', { bubbles: true, cancelable: true })); }
    attachShadow() { return this; }
    animate() { return { finished: Promise.resolve(), cancel() {}, play() {}, pause() {}, addEventListener() {} }; }
}
class HTMLElement extends Element {}
class HTMLAnchorElement extends HTMLElement {
    get href() { const h = this.getAttribute('href'); return h === null ? '' : new URLish(h, D.url()).href; }
    set href(v) { this.setAttribute('href', v); }
}
class HTMLImageElement extends HTMLElement {
    get complete() { return true; }
    get naturalWidth() { return this.offsetWidth; }
    get naturalHeight() { return this.offsetHeight; }
}
// campi: quelli della pagina hanno il valore nel browser (D.field*), quelli creati dagli script lo tengono qui
class HTMLInputElement extends HTMLElement {
    get value() {
        const v = D.fieldGet(this._n);
        if (v !== null) return v;
        if ('_value' in this) return this._value;
        const a = this.getAttribute('value');
        if (a !== null) return a;
        if (this.type === 'checkbox' || this.type === 'radio') return 'on';
        const t = D.tag(this._n);
        if (t === 'select') { const o = this.options[this.selectedIndex]; return o ? o.value : ''; }
        return t === 'textarea' || t === 'option' ? this.textContent : '';
    }
    set value(v) { v = v == null ? '' : String(v); if (D.fieldGet(this._n) !== null) D.fieldSet(this._n, v); else this._value = v; }
    get checked() { const c = D.checked(this._n); return c !== null ? c : '_checked' in this ? this._checked : this.hasAttribute('checked'); }
    set checked(v) { if (D.checked(this._n, !!v) === null) this._checked = !!v; }
    get defaultValue() { return this.getAttribute('value') || ''; }
    set defaultValue(v) { this.setAttribute('value', v); }
    get defaultChecked() { return this.hasAttribute('checked'); }
    set defaultChecked(v) { this.toggleAttribute('checked', !!v); }
    get type() { return (this.getAttribute('type') || (D.tag(this._n) === 'input' ? 'text' : D.tag(this._n) === 'button' ? 'submit' : D.tag(this._n))).toLowerCase(); }
    set type(v) { this.setAttribute('type', v); }
    get selected() { return '_selected' in this ? this._selected : this.hasAttribute('selected'); }
    set selected(v) { this._selected = !!v; }
    get selectedIndex() { const o = this.querySelectorAll('option'); const i = o.findIndex(x => x.selected); return i < 0 && o.length ? 0 : i; }
    set selectedIndex(i) { this.querySelectorAll('option').forEach((o, k) => { o.selected = k === i; }); }
    get options() { return this.querySelectorAll('option'); }
    get labels() { return []; }
    get validity() { return { valid: true, valueMissing: false, typeMismatch: false }; }
    get validationMessage() { return ''; }
    get willValidate() { return true; }
    get form() { return this.closest('form'); }
    select() {}
    setSelectionRange() {}
    checkValidity() { return true; }
    reportValidity() { return true; }
    setCustomValidity() {}
}
// attributi che si leggono e scrivono come proprieta' (el.href, el.lang, ...)
for (const [prop, attr] of [['lang'], ['dir'], ['title'], ['name'], ['placeholder'], ['alt'], ['rel'], ['target'], ['src'],
        ['width'], ['height'], ['htmlFor', 'for'], ['accessKey', 'accesskey'], ['autocomplete'], ['min'], ['max'], ['step'],
        ['pattern'], ['accept'], ['action'], ['method'], ['enctype'], ['download'], ['hreflang'], ['media'], ['sizes'], ['srcset'],
        ['crossOrigin', 'crossorigin'], ['referrerPolicy', 'referrerpolicy'], ['loading'], ['decoding'], ['role'], ['slot'],
        ['inputMode', 'inputmode'], ['enterKeyHint', 'enterkeyhint'], ['contentEditable', 'contenteditable'], ['draggable'],
        ['spellcheck'], ['translate'], ['nonce'], ['integrity'], ['charset'], ['content'], ['httpEquiv', 'http-equiv'],
        ['colSpan', 'colspan'], ['rowSpan', 'rowspan'], ['label'], ['maxLength', 'maxlength'], ['minLength', 'minlength'], ['rows'], ['cols']]) {
    const a = attr || prop.toLowerCase();
    if (Object.getOwnPropertyDescriptor(HTMLElement.prototype, prop)) continue;
    Object.defineProperty(HTMLElement.prototype, prop, {
        get() { return this.getAttribute(a) || ''; },
        set(v) { this.setAttribute(a, v); },
        configurable: true,
    });
}
for (const prop of ['required', 'readOnly', 'multiple', 'autofocus', 'async', 'defer', 'noValidate', 'open', 'controls', 'autoplay', 'loop', 'muted', 'inert', 'isMap', 'noModule']) {
    const a = prop.toLowerCase();
    Object.defineProperty(HTMLElement.prototype, prop, {
        get() { return this.hasAttribute(a); },
        set(v) { this.toggleAttribute(a, !!v); },
        configurable: true,
    });
}
Object.defineProperty(HTMLElement.prototype, 'disabled', {
    get() { return this.hasAttribute('disabled'); }, set(v) { this.toggleAttribute('disabled', !!v); }, configurable: true });
Object.defineProperty(HTMLElement.prototype, 'text', {
    get() { return this.textContent; }, set(v) { this.textContent = v; }, configurable: true });

class HTMLFormElement extends HTMLElement {
    get elements() { return this.querySelectorAll('input,select,textarea,button'); }
    get action() { return this.getAttribute('action') || D.url(); }
    set action(v) { this.setAttribute('action', v); }
    get method() { return (this.getAttribute('method') || 'get').toLowerCase(); }
    set method(v) { this.setAttribute('method', v); }
    submit() { this.requestSubmit(); }
    requestSubmit() {
        const ev = new Event('submit', { bubbles: true, cancelable: true });
        if (!this.dispatchEvent(ev)) return;
        const q = this.elements.filter(e => e.name && !e.disabled && (!['checkbox', 'radio'].includes(e.type) || e.checked) && e.type !== 'submit')
            .map(e => encodeURIComponent(e.name) + '=' + encodeURIComponent(e.value)).join('&');
        if (this.method === 'get') D.navigate(this.action.split('?')[0] + '?' + q);
        else D.log('Invio con POST da script: usa il pulsante del modulo');
    }
    reset() {}
    checkValidity() { return true; }
    reportValidity() { return true; }
}
class HTMLTemplateElement extends HTMLElement {
    get content() { const f = new DocumentFragment(); f.innerHTML = this.innerHTML; return f; }
}
Object.defineProperty(DocumentFragment.prototype, 'innerHTML', { set(v) { D.setHTML(this._n, String(v)); }, get() { return htmlOf(this._n, false); } });

// ---------- indirizzi ----------
class URLish {
    constructor(u, base) {
        u = String(u);
        const abs = /^[a-z][a-z0-9+.-]*:/i.test(u);
        if (!abs) {
            if (base === undefined) throw new TypeError('Invalid URL: ' + u);
            const b = new URLish(base);
            if (u.startsWith('//')) u = b.protocol + u;
            else if (u.startsWith('/')) u = b.origin + u;
            else if (u.startsWith('?')) u = b.origin + b.pathname + u;
            else if (u.startsWith('#')) u = b.origin + b.pathname + b.search + u;
            else u = b.origin + b.pathname.replace(/[^/]*$/, '') + u;
        }
        const m = /^([a-z][a-z0-9+.-]*:)(?:\/\/([^/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/i.exec(u) || [];
        this.protocol = (m[1] || '').toLowerCase();
        this.host = m[2] || '';
        let path = m[3] || '/';
        const parts = [];
        for (const p of path.split('/')) { if (p === '..') parts.pop(); else if (p !== '.') parts.push(p); }
        this.pathname = parts.join('/') || '/';
        if (!this.pathname.startsWith('/') && this.host) this.pathname = '/' + this.pathname;
        this.search = m[4] && m[4] !== '?' ? m[4] : '';
        this.hash = m[5] && m[5] !== '#' ? m[5] : '';
    }
    get hostname() { return this.host.replace(/:\d+$/, ''); }
    get port() { const m = /:(\d+)$/.exec(this.host); return m ? m[1] : ''; }
    get origin() { return this.protocol + '//' + this.host; }
    get href() { return this.origin + this.pathname + this.search + this.hash; }
    set href(v) { Object.assign(this, new URLish(v)); }
    get searchParams() { const self = this; const p = new URLSearchParams(this.search); p._owner = self; return p; }
    toString() { return this.href; }
    toJSON() { return this.href; }
}
class URLSearchParams {
    constructor(init) {
        this._l = [];
        if (typeof init === 'string') {
            for (const part of init.replace(/^\?/, '').split('&')) if (part) {
                const i = part.indexOf('='), dec = s => decodeURIComponent(s.replace(/\+/g, ' '));
                this._l.push(i < 0 ? [dec(part), ''] : [dec(part.slice(0, i)), dec(part.slice(i + 1))]);
            }
        } else if (init && typeof init === 'object') for (const [k, v] of Array.isArray(init) ? init : Object.entries(init)) this._l.push([String(k), String(v)]);
    }
    get(k) { const e = this._l.find(x => x[0] === k); return e ? e[1] : null; }
    getAll(k) { return this._l.filter(x => x[0] === k).map(x => x[1]); }
    has(k) { return this._l.some(x => x[0] === k); }
    set(k, v) { this.delete(k); this._l.push([k, String(v)]); this._sync(); }
    append(k, v) { this._l.push([k, String(v)]); this._sync(); }
    delete(k) { this._l = this._l.filter(x => x[0] !== k); this._sync(); }
    _sync() { if (this._owner) this._owner.search = this._l.length ? '?' + this.toString() : ''; }
    forEach(f) { this._l.forEach(([k, v]) => f(v, k, this)); }
    keys() { return this._l.map(x => x[0])[Symbol.iterator](); }
    values() { return this._l.map(x => x[1])[Symbol.iterator](); }
    entries() { return this._l.map(x => x.slice())[Symbol.iterator](); }
    [Symbol.iterator]() { return this.entries(); }
    toString() { const e = x => encodeURIComponent(x).replace(/%20/g, '+'); return this._l.map(([k, v]) => e(k) + '=' + e(v)).join('&'); }
}

// ---------- documento ----------
class Document extends Node {
    constructor() { super(0); this.readyState = 'loading'; }
    get nodeType() { return 9; }
    get nodeName() { return '#document'; }
    get parentNode() { return null; }
    get documentElement() { return wrap(1); }
    get head() { return wrap(D.select('head', 0, 1)[0]); }
    get body() { return wrap(D.select('body', 0, 1)[0]) || wrap(1); }
    get firstChild() { return wrap(1); }
    get childNodes() { return [wrap(1)]; }
    get children() { return [wrap(1)]; }
    get title() { return D.title(); }
    set title(v) { D.title(String(v)); }
    get cookie() { return D.cookie(); }
    set cookie(v) { D.cookie(String(v)); }
    get URL() { return D.url(); }
    get documentURI() { return D.url(); }
    get referrer() { return ''; }
    get domain() { return new URLish(D.url()).hostname; }
    get location() { return G.location; }
    get defaultView() { return G; }
    get visibilityState() { return 'visible'; }
    get hidden() { return false; }
    get activeElement() { return this.body; }
    get characterSet() { return 'UTF-8'; }
    get compatMode() { return 'CSS1Compat'; }
    get scrollingElement() { return this.documentElement; }
    get forms() { return this.querySelectorAll('form'); }
    get links() { return this.querySelectorAll('a[href]'); }
    get images() { return this.querySelectorAll('img'); }
    get scripts() { return this.querySelectorAll('script'); }
    get currentScript() { return null; }
    getElementById(id) { return wrap(D.byId(String(id))); }
    getElementsByTagName(t) { return D.select(t, 0).map(wrap); }
    getElementsByClassName(c) { return D.select(c.trim().split(/\s+/).map(x => '.' + x).join(''), 0).map(wrap); }
    getElementsByName(n) { return D.select('[name="' + n + '"]', 0).map(wrap); }
    querySelector(s) { return wrap(D.select(s, 0, 1)[0]); }
    querySelectorAll(s) { return D.select(s, 0).map(wrap); }
    createElement(t) { return wrap(D.create(String(t))); }
    createElementNS(ns, t) { return this.createElement(String(t).replace(/^.*:/, '')); }
    createTextNode(s) { return wrap(D.createText(String(s))); }
    createComment() { return wrap(D.createText('')); }
    createDocumentFragment() { return new DocumentFragment(); }
    createEvent() { const e = new Event(''); e.initEvent = function (t, b, c) { this.type = t; this.bubbles = b; this.cancelable = c; }; return e; }
    createRange() { return { selectNodeContents() {}, setStart() {}, setEnd() {}, collapse() {}, getBoundingClientRect() { return { top: 0, left: 0, width: 0, height: 0 }; }, createContextualFragment(h) { const f = new DocumentFragment(); f.innerHTML = h; return f; } }; }
    createTreeWalker(root) { const all = [root, ...root.querySelectorAll('*')]; let i = 0; return { currentNode: root, nextNode() { return (this.currentNode = all[++i] || null); } }; }
    importNode(n, deep) { return n.cloneNode(deep); }
    adoptNode(n) { return n; }
    get implementation() { return implementation; }
    hasFocus() { return true; }
    execCommand() { return false; }
    getSelection() { return { rangeCount: 0, removeAllRanges() {}, addRange() {}, toString() { return ''; } }; }
    elementFromPoint() { return this.body; }
    write(h) { const b = this.body; if (b) b.insertAdjacentHTML('beforeend', h); }
    writeln(h) { this.write(h + '\n'); }
    open() {}
    close() {}
}

// documenti a parte (DOMParser, jQuery.parseHTML): un albero staccato dalla pagina
function detachedDocument(title) {
    const html = G.document.createElement('html'), head = G.document.createElement('head'), body = G.document.createElement('body');
    html.append(head, body);
    if (title) { const t = G.document.createElement('title'); t.textContent = title; head.append(t); }
    const doc = Object.create(G.document);
    Object.defineProperties(doc, {
        documentElement: { value: html }, head: { value: head }, body: { value: body },
        querySelector: { value: s => html.querySelector(s) }, querySelectorAll: { value: s => html.querySelectorAll(s) },
        getElementById: { value: id => html.querySelector('#' + CSS.escape(id)) },
        getElementsByTagName: { value: t => html.getElementsByTagName(t) },
        title: { get: () => (html.querySelector('title') || { textContent: '' }).textContent },
    });
    return doc;
}
const implementation = { createHTMLDocument: detachedDocument, hasFeature: () => true, createDocument: () => detachedDocument() };
class DOMParser {
    parseFromString(s) {
        const d = detachedDocument();
        const m = /<body[^>]*>([\s\S]*)<\/body>/i.exec(s), h = /<head[^>]*>([\s\S]*)<\/head>/i.exec(s);
        if (h) d.head.innerHTML = h[1];
        d.body.innerHTML = m ? m[1] : s.replace(/<\/?(html|head|body)[^>]*>/gi, '');
        return d;
    }
}


// ---------- testo, byte, file ----------
class DOMException extends Error {
    constructor(message, name) { super(message || ''); this.name = name || 'Error'; }
    get code() { return { IndexSizeError: 1, NotFoundError: 8, NotSupportedError: 9, InvalidStateError: 11, SyntaxError: 12, NetworkError: 19, AbortError: 20, TimeoutError: 23, DataCloneError: 25 }[this.name] || 0; }
}
function bytesOf(x) {
    if (x instanceof Uint8Array) return x;
    if (x instanceof ArrayBuffer) return new Uint8Array(x);
    if (ArrayBuffer.isView(x)) return new Uint8Array(x.buffer, x.byteOffset, x.byteLength);
    if (x instanceof Blob) return x._b;
    return D.encode(String(x));
}
function joinBytes(list) {
    let n = 0;
    for (const b of list) n += b.length;
    const out = new Uint8Array(n);
    n = 0;
    for (const b of list) { out.set(b, n); n += b.length; }
    return out;
}
class TextEncoder {
    get encoding() { return 'utf-8'; }
    encode(s) { return D.encode(s === undefined ? '' : String(s)); }
    encodeInto(s, dest) { const b = this.encode(s), n = Math.min(b.length, dest.length); dest.set(b.subarray(0, n)); return { read: String(s).length, written: n }; }
}
class TextDecoder {
    constructor(label, opt) {
        this._enc = String(label || 'utf-8').toLowerCase().trim();
        this.fatal = !!(opt && opt.fatal);
        this.ignoreBOM = !!(opt && opt.ignoreBOM);
        if (!['utf-8', 'utf8', 'unicode-1-1-utf-8', 'latin1', 'iso-8859-1', 'windows-1252', 'ascii', 'us-ascii'].includes(this._enc))
            throw new RangeError('The encoding label provided (\'' + label + '\') is invalid.');
    }
    get encoding() { return this._enc.startsWith('utf') || this._enc.startsWith('unicode') ? 'utf-8' : 'windows-1252'; }
    decode(x) {
        if (x === undefined) return '';
        let b = bytesOf(x);
        if (this.encoding !== 'utf-8') { let s = ''; for (let i = 0; i < b.length; i++) s += String.fromCharCode(b[i]); return s; }
        if (!this.ignoreBOM && b.length >= 3 && b[0] === 0xEF && b[1] === 0xBB && b[2] === 0xBF) b = b.subarray(3);
        return D.decode(b);
    }
}
class Blob {
    constructor(parts, opt) {
        this._b = joinBytes((parts || []).map(bytesOf));
        this.type = opt && opt.type ? String(opt.type).toLowerCase() : '';
    }
    get size() { return this._b.length; }
    slice(a, b, type) { const x = new Blob([], { type }); x._b = this._b.slice(a, b); return x; }
    text() { return Promise.resolve(D.decode(this._b)); }
    arrayBuffer() { return Promise.resolve(this._b.slice().buffer); }
    bytes() { return Promise.resolve(this._b.slice()); }
    stream() { return new ReadableStream({ start: c => { c.enqueue(this._b.slice()); c.close(); } }); }
}
class File extends Blob {
    constructor(parts, name, opt) { super(parts, opt); this.name = String(name); this.lastModified = (opt && opt.lastModified) || Date.now(); }
}
class FileReader extends EventTarget {
    constructor() { super(); this.readyState = 0; this.result = null; this.error = null; }
    _read(blob, f) {
        this.readyState = 1;
        Promise.resolve().then(() => {
            this.result = f(blob._b);
            this.readyState = 2;
            this.dispatchEvent(new Event('load'));
            this.dispatchEvent(new Event('loadend'));
        });
    }
    readAsText(b) { this._read(b, x => D.decode(x)); }
    readAsArrayBuffer(b) { this._read(b, x => x.slice().buffer); }
    readAsDataURL(b) { this._read(b, x => { let s = ''; for (let i = 0; i < x.length; i++) s += String.fromCharCode(x[i]); return 'data:' + (b.type || 'application/octet-stream') + ';base64,' + G.btoa(s); }); }
    readAsBinaryString(b) { this._read(b, x => { let s = ''; for (let i = 0; i < x.length; i++) s += String.fromCharCode(x[i]); return s; }); }
    abort() {}
}
class FormData {
    constructor(form) {
        this._l = [];
        if (form && form.elements)
            for (const e of form.elements)
                if (e.name && !e.disabled && (!['checkbox', 'radio'].includes(e.type) || e.checked) && !['submit', 'button', 'reset', 'file'].includes(e.type))
                    this._l.push([e.name, e.value]);
    }
    append(k, v, name) { this._l.push([String(k), v instanceof Blob ? (v instanceof File || name === undefined ? v : new File([v], name, { type: v.type })) : String(v)]); }
    set(k, v, name) { this.delete(k); this.append(k, v, name); }
    get(k) { const e = this._l.find(x => x[0] === k); return e ? e[1] : null; }
    getAll(k) { return this._l.filter(x => x[0] === k).map(x => x[1]); }
    has(k) { return this._l.some(x => x[0] === k); }
    delete(k) { this._l = this._l.filter(x => x[0] !== k); }
    forEach(f) { this._l.forEach(([k, v]) => f(v, k, this)); }
    keys() { return this._l.map(x => x[0])[Symbol.iterator](); }
    values() { return this._l.map(x => x[1])[Symbol.iterator](); }
    entries() { return this._l.map(x => x.slice())[Symbol.iterator](); }
    [Symbol.iterator]() { return this.entries(); }
}
// un flusso minimo: abbastanza per response.body.getReader() e per chi controlla che esista
class ReadableStream {
    constructor(src) {
        this._q = []; this._done = false; this._wait = null; this.locked = false;
        const c = { enqueue: x => { this._q.push(x); this._wake(); }, close: () => { this._done = true; this._wake(); }, error: e => { this._err = e; this._wake(); } };
        if (src && src.start) try { src.start(c); } catch (e) { this._err = e; }
    }
    _wake() { if (this._wait) { const w = this._wait; this._wait = null; w(); } }
    getReader() {
        this.locked = true;
        const s = this;
        return {
            read() {
                return new Promise((res, rej) => {
                    const go = () => {
                        if (s._err) rej(s._err);
                        else if (s._q.length) res({ value: s._q.shift(), done: false });
                        else if (s._done) res({ value: undefined, done: true });
                        else s._wait = go;
                    };
                    go();
                });
            },
            releaseLock() { s.locked = false; }, cancel() { s._done = true; return Promise.resolve(); }, closed: Promise.resolve(),
        };
    }
    cancel() { this._done = true; return Promise.resolve(); }
    async *[Symbol.asyncIterator]() { const r = this.getReader(); for (;;) { const { value, done } = await r.read(); if (done) return; yield value; } }
}

// ---------- canvas 2D ----------
// Lo stato (colori, trasformazioni, percorsi) sta qui; il disegno vero lo fa js.c su poligoni gia' trasformati.
const NAMED = { black: 0x000000, white: 0xffffff, red: 0xff0000, green: 0x008000, blue: 0x0000ff, yellow: 0xffff00, orange: 0xffa500,
    purple: 0x800080, gray: 0x808080, grey: 0x808080, silver: 0xc0c0c0, maroon: 0x800000, olive: 0x808000, lime: 0x00ff00, aqua: 0x00ffff,
    cyan: 0x00ffff, teal: 0x008080, navy: 0x000080, fuchsia: 0xff00ff, magenta: 0xff00ff, pink: 0xffc0cb, brown: 0xa52a2a, gold: 0xffd700,
    indigo: 0x4b0082, violet: 0xee82ee, coral: 0xff7f50, salmon: 0xfa8072, tomato: 0xff6347, crimson: 0xdc143c, khaki: 0xf0e68c,
    beige: 0xf5f5dc, tan: 0xd2b48c, chocolate: 0xd2691e, darkgray: 0xa9a9a9, darkgrey: 0xa9a9a9, lightgray: 0xd3d3d3, lightgrey: 0xd3d3d3,
    darkblue: 0x00008b, darkgreen: 0x006400, darkred: 0x8b0000, lightblue: 0xadd8e6, lightgreen: 0x90ee90, skyblue: 0x87ceeb,
    steelblue: 0x4682b4, royalblue: 0x4169e1, dodgerblue: 0x1e90ff, deepskyblue: 0x00bfff, seagreen: 0x2e8b57, forestgreen: 0x228b22,
    limegreen: 0x32cd32, orangered: 0xff4500, hotpink: 0xff69b4, deeppink: 0xff1493, slategray: 0x708090, slategrey: 0x708090,
    dimgray: 0x696969, dimgrey: 0x696969, whitesmoke: 0xf5f5f5, gainsboro: 0xdcdcdc, ivory: 0xfffff0, lavender: 0xe6e6fa, turquoise: 0x40e0d0,
    rebeccapurple: 0x663399, darkorange: 0xff8c00, midnightblue: 0x191970, firebrick: 0xb22222, goldenrod: 0xdaa520, plum: 0xdda0dd };
function hsl2rgb(h, s, l) {
    h = ((h % 360) + 360) % 360 / 360; s = Math.min(1, Math.max(0, s)); l = Math.min(1, Math.max(0, l));
    const f = t => { t = (t + 1) % 1; return t < 1 / 6 ? p + (q - p) * 6 * t : t < 1 / 2 ? q : t < 2 / 3 ? p + (q - p) * (2 / 3 - t) * 6 : p; };
    const q = l < 0.5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q;
    return [f(h + 1 / 3), f(h), f(h - 1 / 3)].map(x => Math.round(x * 255));
}
// colore CSS -> ARGB (numero), null se non e' un colore
function parseColor(c) {
    c = String(c).trim().toLowerCase();
    if (c === 'transparent') return 0;
    if (c in NAMED) return (0xff000000 | NAMED[c]) >>> 0;
    let m = /^#([0-9a-f]{3,8})$/.exec(c);
    if (m) {
        let h = m[1];
        if (h.length === 3 || h.length === 4) h = [...h].map(x => x + x).join('');
        if (h.length !== 6 && h.length !== 8) return null;
        const a = h.length === 8 ? parseInt(h.slice(6), 16) : 255;
        return ((a << 24) | parseInt(h.slice(0, 6), 16)) >>> 0;
    }
    m = /^(rgba?|hsla?)\(([^)]*)\)$/.exec(c);
    if (!m) return null;
    const parts = m[2].split(/[\s,\/]+/).filter(Boolean);
    if (parts.length < 3) return null;
    let alpha = parts[3] === undefined ? 1 : parts[3].endsWith('%') ? parseFloat(parts[3]) / 100 : parseFloat(parts[3]);
    let rgb;
    if (m[1].startsWith('rgb')) rgb = parts.slice(0, 3).map(x => x.endsWith('%') ? parseFloat(x) * 2.55 : parseFloat(x));
    else rgb = hsl2rgb(parseFloat(parts[0]), parseFloat(parts[1]) / 100, parseFloat(parts[2]) / 100);
    if (rgb.some(x => isNaN(x)) || isNaN(alpha)) return null;
    rgb = rgb.map(x => Math.round(Math.min(255, Math.max(0, x))));
    return ((Math.round(Math.min(1, Math.max(0, alpha)) * 255) << 24) | (rgb[0] << 16) | (rgb[1] << 8) | rgb[2]) >>> 0;
}
function colorText(v) {
    const a = v >>> 24, hex = '#' + (v & 0xffffff).toString(16).padStart(6, '0');
    return a === 255 ? hex : 'rgba(' + (v >> 16 & 255) + ', ' + (v >> 8 & 255) + ', ' + (v & 255) + ', ' + +(a / 255).toFixed(3) + ')';
}
function matMul(a, b) {
    return [a[0] * b[0] + a[2] * b[1], a[1] * b[0] + a[3] * b[1], a[0] * b[2] + a[2] * b[3], a[1] * b[2] + a[3] * b[3],
            a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5]];
}
function matInv(m) {
    const d = m[0] * m[3] - m[1] * m[2];
    if (!d) return [0, 0, 0, 0, 0, 0];
    const i = [m[3] / d, -m[1] / d, -m[2] / d, m[0] / d, 0, 0];
    i[4] = -(i[0] * m[4] + i[2] * m[5]); i[5] = -(i[1] * m[4] + i[3] * m[5]);
    return i;
}
// le sfumature si disegnano in js.c: qui si prepara [tipo, matrice inversa, parametri, tappe]
class CanvasGradient {
    constructor(kind, params) { this._kind = kind || 1; this._p = params || [0, 0, 0, 0]; this._stops = []; }
    addColorStop(o, c) {
        o = +o;
        if (!(o >= 0 && o <= 1)) throw new DOMException('offset out of range', 'IndexSizeError');
        const v = parseColor(c);
        if (v === null) throw new DOMException('bad color', 'SyntaxError');
        let i = this._stops.length;
        while (i > 0 && this._stops[i - 1][0] > o) i--;
        this._stops.splice(i, 0, [o, v]);
    }
    _desc(m) {
        const out = [this._kind, ...matInv(m), ...this._p, this._stops.length];
        for (const [o, c] of this._stops.slice(0, 256)) out.push(o, c);
        return out;
    }
}
class CanvasPattern {
    constructor(img, rep) {
        this._img = img;
        rep = rep == null || rep === '' ? 'repeat' : String(rep);
        this._rep = rep === 'repeat' ? 3 : rep === 'repeat-x' ? 1 : rep === 'repeat-y' ? 2 : 0;
        this._m = [1, 0, 0, 1, 0, 0];
    }
    setTransform(t) {
        if (!t) { this._m = [1, 0, 0, 1, 0, 0]; return; }
        this._m = [t.a ?? t.m11 ?? 1, t.b ?? t.m12 ?? 0, t.c ?? t.m21 ?? 0, t.d ?? t.m22 ?? 1, t.e ?? t.m41 ?? 0, t.f ?? t.m42 ?? 0];
    }
    _desc(m) { return [4, ...matInv(matMul(m, this._m)), this._img._n, this._rep]; }
}
const COMP = { 'source-over': 0, 'destination-over': 1, 'destination-out': 2, 'destination-in': 3, 'source-in': 4, 'source-atop': 5,
               'lighter': 6, 'copy': 7, 'xor': 8, 'multiply': 9, 'screen': 10, 'darken': 11, 'lighten': 12, 'source-out': 4,
               'destination-atop': 1, 'overlay': 9, 'color-dodge': 10, 'color-burn': 9, 'hard-light': 9, 'soft-light': 10,
               'difference': 0, 'exclusion': 0, 'hue': 0, 'saturation': 0, 'color': 0, 'luminosity': 0 };
// PNG senza compressione (blocchi "stored" di zlib): basta per toDataURL e toBlob
let crcTable = null;
function pngEncode(w, h, rgba) {
    if (!crcTable) { crcTable = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; crcTable[n] = c >>> 0; } }
    const crc = (b, from, to) => { let c = 0xffffffff; for (let i = from; i < to; i++) c = crcTable[(c ^ b[i]) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
    const raw = new Uint8Array((w * 4 + 1) * h);
    for (let y = 0; y < h; y++) raw.set(rgba.subarray(y * w * 4, (y + 1) * w * 4), y * (w * 4 + 1) + 1);
    const blocks = Math.max(1, Math.ceil(raw.length / 65535));
    const z = new Uint8Array(2 + raw.length + blocks * 5 + 4);
    let o = 0, a1 = 1, a2 = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    for (let i = 0; i < blocks; i++) {
        const part = raw.subarray(i * 65535, Math.min(raw.length, (i + 1) * 65535)), n = part.length;
        z[o++] = i === blocks - 1 ? 1 : 0; z[o++] = n & 255; z[o++] = n >> 8; z[o++] = ~n & 255; z[o++] = (~n >> 8) & 255;
        z.set(part, o); o += n;
    }
    for (let i = 0; i < raw.length; i++) { a1 = (a1 + raw[i]) % 65521; a2 = (a2 + a1) % 65521; }
    const ad = ((a2 << 16) | a1) >>> 0;
    z[o++] = ad >>> 24; z[o++] = ad >>> 16 & 255; z[o++] = ad >>> 8 & 255; z[o++] = ad & 255;
    const chunks = [];
    const chunk = (type, data) => {
        const c = new Uint8Array(12 + data.length), dv = new DataView(c.buffer);
        dv.setUint32(0, data.length);
        for (let i = 0; i < 4; i++) c[4 + i] = type.charCodeAt(i);
        c.set(data, 8);
        dv.setUint32(8 + data.length, crc(c, 4, 8 + data.length));
        chunks.push(c);
    };
    const hd = new Uint8Array(13), hv = new DataView(hd.buffer);
    hv.setUint32(0, w); hv.setUint32(4, h); hd[8] = 8; hd[9] = 6;
    chunk('IHDR', hd); chunk('IDAT', z.subarray(0, o)); chunk('IEND', new Uint8Array(0));
    return joinBytes([new Uint8Array([137, 80, 78, 71, 13, 10, 26, 10]), ...chunks]);
}
function bytesToBase64(b) {
    let s = '';
    for (let i = 0; i < b.length; i += 8192) s += String.fromCharCode.apply(null, b.subarray(i, i + 8192));
    return G.btoa(s);
}
// tratteggio: spezza una linea (punti x,y) in pezzi aperti
function dashLine(pts, dash, offset) {
    const out = [], total = dash.reduce((a, b) => a + b, 0);
    if (!(total > 0)) return [pts];
    let k = 0, left = dash[0], on = true;
    offset = ((offset % total) + total) % total;
    while (offset > 0) { if (offset >= left) { offset -= left; k = (k + 1) % dash.length; left = dash[k]; on = !on; } else { left -= offset; offset = 0; } }
    let cur = on ? [pts[0], pts[1]] : null;
    for (let i = 0; i + 3 < pts.length; i += 2) {
        let x0 = pts[i], y0 = pts[i + 1];
        const x1 = pts[i + 2], y1 = pts[i + 3];
        let len = Math.hypot(x1 - x0, y1 - y0);
        while (len > 0) {
            const step = Math.min(left, len), t = step / len;
            const nx = x0 + (x1 - x0) * t, ny = y0 + (y1 - y0) * t;
            if (on) cur.push(nx, ny);
            x0 = nx; y0 = ny; len -= step; left -= step;
            if (left <= 1e-9) {
                if (on && cur.length >= 4) out.push(cur);
                on = !on; k = (k + 1) % dash.length; left = dash[k];
                cur = on ? [x0, y0] : null;
            }
        }
    }
    if (on && cur && cur.length >= 4) out.push(cur);
    return out;
}
class ImageData {
    constructor(a, b, c) {
        if (a instanceof Uint8ClampedArray) { this.data = a; this.width = b; this.height = c || a.length / 4 / b; }
        else { this.width = a | 0; this.height = b | 0; this.data = new Uint8ClampedArray(this.width * this.height * 4); }
        this.colorSpace = 'srgb';
    }
}
let fontHeights = null;
function pickFont(spec) {
    const m = /(?:^|\s)(\d*\.?\d+)(px|pt|em|rem|%)?/.exec(spec) || [], unit = m[2] || 'px';
    let px = parseFloat(m[1]) || 10;
    if (unit === 'pt') px *= 4 / 3; else if (unit === 'em' || unit === 'rem') px *= 16; else if (unit === '%') px *= 0.16;
    const bold = /\b(bold|[6-9]00)\b/.test(spec), italic = /\bitalic|oblique\b/.test(spec);
    const fam = spec.toLowerCase();
    let list = /mono|courier|consol/.test(fam) ? [5] : /(^|[\s,"'])serif|times|georgia/.test(fam) ? [7, 8] : bold ? [2, 3, 4] : italic ? [6] : [0, 1, 3, 4];
    fontHeights = fontHeights || D.fontHeights();
    let best = list[0];
    for (const f of list) if (Math.abs(fontHeights[f] - px * 1.25) < Math.abs(fontHeights[best] - px * 1.25)) best = f;
    return best;
}

// costruzione dei percorsi, comune a CanvasRenderingContext2D e Path2D: punti gia' trasformati da _pt
const pathMethods = {
    _cur() { const s = this._sub[this._sub.length - 1]; return s && s.length >= 2 ? [s[s.length - 2], s[s.length - 1]] : null; },
    _add(x, y) { const p = this._pt(x, y); if (!this._sub.length) this._sub.push([]); this._sub[this._sub.length - 1].push(p[0], p[1]); this._last = [x, y]; },
    moveTo(x, y) { if (!isFinite(x) || !isFinite(y)) return; const p = this._pt(x, y); this._sub.push([p[0], p[1]]); this._last = [x, y]; this._start = [x, y]; },
    lineTo(x, y) { if (!isFinite(x) || !isFinite(y)) return; if (!this._sub.length) this.moveTo(x, y); else this._add(x, y); },
    closePath() { const s = this._sub[this._sub.length - 1]; if (s && s.length) { s.closed = true; if (this._start) this.moveTo(...this._start); } },
    rect(x, y, w, h) { this.moveTo(x, y); this._add(x + w, y); this._add(x + w, y + h); this._add(x, y + h); this.closePath(); },
    roundRect(x, y, w, h, r) {
        let rr = Array.isArray(r) ? r : [r === undefined ? 0 : r];
        rr = rr.map(v => typeof v === 'object' ? +v.x || 0 : +v || 0);
        const [a, b, c, d] = rr.length === 1 ? [rr[0], rr[0], rr[0], rr[0]] : rr.length === 2 ? [rr[0], rr[1], rr[0], rr[1]] : rr.length === 3 ? [rr[0], rr[1], rr[2], rr[1]] : rr;
        const k = Math.min(1, Math.abs(w) / Math.max(1e-9, a + b, c + d), Math.abs(h) / Math.max(1e-9, a + d, b + c));
        this.moveTo(x + a * k, y);
        this.arc(x + w - b * k, y + b * k, b * k, -Math.PI / 2, 0);
        this.arc(x + w - c * k, y + h - c * k, c * k, 0, Math.PI / 2);
        this.arc(x + d * k, y + h - d * k, d * k, Math.PI / 2, Math.PI);
        this.arc(x + a * k, y + a * k, a * k, Math.PI, Math.PI * 1.5);
        this.closePath();
    },
    arc(x, y, r, a0, a1, ccw) { this.ellipse(x, y, r, r, 0, a0, a1, ccw); },
    ellipse(x, y, rx, ry, rot, a0, a1, ccw) {
        if (![x, y, rx, ry, a0, a1].every(isFinite) || rx < 0 || ry < 0) { if (rx < 0 || ry < 0) throw new DOMException('negative radius', 'IndexSizeError'); return; }
        let sweep = a1 - a0;
        const T = Math.PI * 2;
        if (!ccw && sweep >= T) sweep = T; else if (ccw && -sweep >= T) sweep = -T;
        else { sweep %= T; if (!ccw && sweep < 0) sweep += T; if (ccw && sweep > 0) sweep -= T; }
        const steps = Math.max(4, Math.min(256, Math.ceil(Math.abs(sweep) * Math.max(rx, ry) * this._scale() / 3)));
        const cr = Math.cos(rot || 0), sr = Math.sin(rot || 0);
        for (let i = 0; i <= steps; i++) {
            const a = a0 + sweep * i / steps, px = Math.cos(a) * rx, py = Math.sin(a) * ry;
            const X = x + px * cr - py * sr, Y = y + px * sr + py * cr;
            if (i === 0 && !this._sub.length) this.moveTo(X, Y); else this._add(X, Y);
        }
    },
    arcTo(x1, y1, x2, y2, r) {
        const p0 = this._last;
        if (!p0) { this.moveTo(x1, y1); return; }
        const [x0, y0] = p0, d1x = x0 - x1, d1y = y0 - y1, d2x = x2 - x1, d2y = y2 - y1;
        const l1 = Math.hypot(d1x, d1y), l2 = Math.hypot(d2x, d2y), cross = d1x * d2y - d1y * d2x;
        if (!r || !l1 || !l2 || Math.abs(cross) < 1e-9) { this.lineTo(x1, y1); return; }
        const ang = Math.acos(Math.max(-1, Math.min(1, (d1x * d2x + d1y * d2y) / (l1 * l2)))), t = r / Math.tan(ang / 2);
        const tx0 = x1 + d1x / l1 * t, ty0 = y1 + d1y / l1 * t, tx1 = x1 + d2x / l2 * t, ty1 = y1 + d2y / l2 * t;
        const bx = d1x / l1 + d2x / l2, by = d1y / l1 + d2y / l2, bl = Math.hypot(bx, by), dist = r / Math.sin(ang / 2);
        const cx = x1 + bx / bl * dist, cy = y1 + by / bl * dist;
        this.lineTo(tx0, ty0);
        this.arc(cx, cy, r, Math.atan2(ty0 - cy, tx0 - cx), Math.atan2(ty1 - cy, tx1 - cx), cross > 0);
    },
    quadraticCurveTo(cx, cy, x, y) {
        const p = this._last || [cx, cy];
        if (!this._sub.length) this.moveTo(p[0], p[1]);
        const n = 16;
        for (let i = 1; i <= n; i++) { const t = i / n, u = 1 - t; this._add(u * u * p[0] + 2 * u * t * cx + t * t * x, u * u * p[1] + 2 * u * t * cy + t * t * y); }
    },
    bezierCurveTo(c1x, c1y, c2x, c2y, x, y) {
        const p = this._last || [c1x, c1y];
        if (!this._sub.length) this.moveTo(p[0], p[1]);
        const n = 20;
        for (let i = 1; i <= n; i++) {
            const t = i / n, u = 1 - t;
            this._add(u * u * u * p[0] + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * x, u * u * u * p[1] + 3 * u * u * t * c1y + 3 * u * t * t * c2y + t * t * t * y);
        }
    },
};
class Path2D {
    constructor(p) {
        this._sub = p instanceof Path2D ? p._sub.map(s => { const c = s.slice(); c.closed = s.closed; return c; }) : [];
        if (typeof p === 'string') svgPath(this, p);
    }
    _pt(x, y) { return [x, y]; }
    _scale() { return 1; }
    addPath(p) { for (const s of p._sub) { const c = s.slice(); c.closed = s.closed; this._sub.push(c); } }
}
Object.assign(Path2D.prototype, pathMethods);
// percorsi SVG semplici (M L H V C Q Z e le minuscole) per new Path2D('M0 0 L10 10')
function svgPath(p, d) {
    const tok = String(d).match(/[a-zA-Z]|-?(?:\d*\.\d+|\d+\.?)(?:e[-+]?\d+)?/g) || [];
    let i = 0, cmd = '', x = 0, y = 0;
    const num = () => +tok[i++];
    while (i < tok.length) {
        if (/[a-zA-Z]/.test(tok[i])) cmd = tok[i++];
        const rel = cmd === cmd.toLowerCase(), C = cmd.toUpperCase(), ox = rel ? x : 0, oy = rel ? y : 0;
        if (C === 'Z') { p.closePath(); continue; }
        if (C === 'M') { x = ox + num(); y = oy + num(); p.moveTo(x, y); cmd = rel ? 'l' : 'L'; }
        else if (C === 'L') { x = ox + num(); y = oy + num(); p.lineTo(x, y); }
        else if (C === 'H') { x = (rel ? x : 0) + num(); p.lineTo(x, y); }
        else if (C === 'V') { y = (rel ? y : 0) + num(); p.lineTo(x, y); }
        else if (C === 'C') { const a = [num(), num(), num(), num(), num(), num()]; p.bezierCurveTo(ox + a[0], oy + a[1], ox + a[2], oy + a[3], ox + a[4], oy + a[5]); x = ox + a[4]; y = oy + a[5]; }
        else if (C === 'Q') { const a = [num(), num(), num(), num()]; p.quadraticCurveTo(ox + a[0], oy + a[1], ox + a[2], oy + a[3]); x = ox + a[2]; y = oy + a[3]; }
        else i++;
    }
}

class CanvasRenderingContext2D {
    constructor(canvas) { this.canvas = canvas; this._reset(); }
    _reset() {
        this._s = { fill: 0xff000000, stroke: 0xff000000, fillStyle: '#000000', strokeStyle: '#000000', lineWidth: 1, alpha: 1,
                    font: '10px sans-serif', textAlign: 'start', textBaseline: 'alphabetic', m: [1, 0, 0, 1, 0, 0], lineCap: 'butt',
                    lineJoin: 'miter', miterLimit: 10, dash: [], dashOffset: 0, comp: 'source-over', smoothing: true,
                    shadowColor: 'rgba(0, 0, 0, 0)', shadowBlur: 0, shadowOffsetX: 0, shadowOffsetY: 0, filter: 'none', direction: 'inherit' };
        this._s.clip = null;
        this._clipSent = null;
        this._stack = [];
        this._sub = [];
    }
    get _n() { return this.canvas._n; }
    _paint(k) {
        const st = this._s[k + 'Style'];
        if (st instanceof CanvasGradient || st instanceof CanvasPattern)
            return [((Math.round(this._s.alpha * 255) << 24) | 0xffffff) >>> 0, st._desc(this._s.m)];
        return [this._col(this._s[k]), undefined];
    }
    _op() { return COMP[this._s.comp] || 0; }
    _sync() {                                       // il ritaglio in js.c segue quello dello stato attuale
        if (this._clipSent === this._s.clip) return;
        D.canvasClip(this._n, null);
        for (const c of this._s.clip || []) D.canvasClip(this._n, c[0], c[1]);
        this._clipSent = this._s.clip;
    }
    _pt(x, y) { const m = this._s.m; return [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]]; }
    _scale() { const m = this._s.m; return Math.sqrt(Math.abs(m[0] * m[3] - m[1] * m[2])) || 1; }
    _col(v) { const a = Math.round((v >>> 24) * this._s.alpha); return ((a << 24) | (v & 0xffffff)) >>> 0; }
    // stato
    save() { this._stack.push(Object.assign({}, this._s, { m: this._s.m.slice(), dash: this._s.dash.slice() })); }
    restore() { if (this._stack.length) this._s = this._stack.pop(); }
    reset() { this._reset(); D.canvasClip(this._n, null); D.canvasClear(this._n, 0, 0, 1e6, 1e6); }
    isContextLost() { return false; }
    getContextAttributes() { return { alpha: true, desynchronized: false, colorSpace: 'srgb', willReadFrequently: false }; }
    get fillStyle() { return this._s.fillStyle; }
    set fillStyle(v) { this._style('fill', v); }
    get strokeStyle() { return this._s.strokeStyle; }
    set strokeStyle(v) { this._style('stroke', v); }
    _style(k, v) {
        if (v instanceof CanvasGradient || v instanceof CanvasPattern) { this._s[k + 'Style'] = v; return; }
        const c = parseColor(v);
        if (c === null) return;
        this._s[k] = c;
        this._s[k + 'Style'] = colorText(c);
    }
    get globalAlpha() { return this._s.alpha; }
    set globalAlpha(v) { v = +v; if (v >= 0 && v <= 1) this._s.alpha = v; }
    get lineWidth() { return this._s.lineWidth; }
    set lineWidth(v) { v = +v; if (v > 0 && isFinite(v)) this._s.lineWidth = v; }
    get font() { return this._s.font; }
    set font(v) { this._s.font = String(v); }
    getTransform() { const m = this._s.m; return { a: m[0], b: m[1], c: m[2], d: m[3], e: m[4], f: m[5], is2D: true, isIdentity: m.join() === '1,0,0,1,0,0' }; }
    setTransform(a, b, c, d, e, f) {
        if (typeof a === 'object' && a) { const o = a; a = o.a ?? o.m11 ?? 1; b = o.b ?? o.m12 ?? 0; c = o.c ?? o.m21 ?? 0; d = o.d ?? o.m22 ?? 1; e = o.e ?? o.m41 ?? 0; f = o.f ?? o.m42 ?? 0; }
        else if (a === undefined) { a = d = 1; b = c = e = f = 0; }
        if ([a, b, c, d, e, f].every(isFinite)) this._s.m = [a, b, c, d, e, f];
    }
    resetTransform() { this._s.m = [1, 0, 0, 1, 0, 0]; }
    transform(a, b, c, d, e, f) {
        if (![a, b, c, d, e, f].every(isFinite)) return;
        const m = this._s.m;
        this._s.m = [m[0] * a + m[2] * b, m[1] * a + m[3] * b, m[0] * c + m[2] * d, m[1] * c + m[3] * d, m[0] * e + m[2] * f + m[4], m[1] * e + m[3] * f + m[5]];
    }
    translate(x, y) { this.transform(1, 0, 0, 1, x, y); }
    scale(x, y) { this.transform(x, 0, 0, y, 0, 0); }
    rotate(a) { const c = Math.cos(a), s = Math.sin(a); this.transform(c, s, -s, c, 0, 0); }
    setLineDash(d) { if (Array.isArray(d)) this._s.dash = d.slice(); }
    getLineDash() { return this._s.dash.slice(); }
    // percorsi
    beginPath() { this._sub = []; this._last = null; }
    _flat(subs) {
        const out = [];
        for (const s of subs) if (s.length >= 4) { for (const v of s) out.push(v); out.push(NaN, NaN); }
        return out;
    }
    _subsOf(p) {
        if (!(p instanceof Path2D)) return this._sub;
        return p._sub.map(s => { const o = []; for (let i = 0; i < s.length; i += 2) o.push(...this._pt(s[i], s[i + 1])); o.closed = s.closed; return o; });
    }
    fill(a, b) {
        const path = a instanceof Path2D ? a : null, rule = (path ? b : a) === 'evenodd' ? 1 : 0;
        const pts = this._flat(this._subsOf(path));
        if (!pts.length) return;
        this._sync();
        const [c, p] = this._paint('fill');
        D.canvasFill(this._n, pts, c, rule, p, this._op());
    }
    // ogni tratto diventa un rettangolo, ogni angolo un disco: tutti girati nello stesso verso, cosi' si uniscono
    stroke(path) {
        const w = this._s.lineWidth * this._scale() / 2, polys = [], round = this._s.lineJoin === 'round' || this._s.lineCap === 'round';
        const disc = (x, y) => { const n = Math.max(8, Math.min(48, Math.ceil(w * 2))); const p = []; for (let i = 0; i < n; i++) { const a = -i / n * Math.PI * 2; p.push(x + Math.cos(a) * w, y + Math.sin(a) * w); } polys.push(p); };
        const lines = [], sc = this._scale(), dash = this._s.dash.length % 2 ? this._s.dash.concat(this._s.dash) : this._s.dash;
        for (const s of this._subsOf(path instanceof Path2D ? path : null)) {
            const pts = s.slice();
            if (s.closed && pts.length >= 4) pts.push(pts[0], pts[1]);
            if (pts.length < 4) continue;
            if (dash.length) for (const d of dashLine(pts, dash.map(x => x * sc), this._s.dashOffset * sc)) lines.push(Object.assign(d, { closed: false }));
            else lines.push(Object.assign(pts, { closed: s.closed }));
        }
        for (const pts of lines) {
            const s = pts;
            const n = pts.length / 2;
            for (let i = 0; i + 1 < n; i++) {
                let x0 = pts[2 * i], y0 = pts[2 * i + 1], x1 = pts[2 * i + 2], y1 = pts[2 * i + 3];
                const len = Math.hypot(x1 - x0, y1 - y0);
                if (!len) continue;
                const nx = -(y1 - y0) / len * w, ny = (x1 - x0) / len * w;
                if (this._s.lineCap === 'square' && !s.closed) {
                    const ex = (x1 - x0) / len * w, ey = (y1 - y0) / len * w;
                    if (i === 0) { x0 -= ex; y0 -= ey; }
                    if (i + 2 === n) { x1 += ex; y1 += ey; }
                }
                polys.push([x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny]);
                if (i > 0 && w > 1) {                           // angolo: un disco (o il punto di raccordo) per non lasciare buchi
                    if (round || w > 1.5) disc(x0, y0);
                }
            }
            if (this._s.lineCap === 'round' && !s.closed) { disc(pts[0], pts[1]); disc(pts[pts.length - 2], pts[pts.length - 1]); }
        }
        const flat = [];
        for (const p of polys) {
            let area = 0;
            for (let i = 0; i < p.length; i += 2) { const j = (i + 2) % p.length; area += p[i] * p[j + 1] - p[j] * p[i + 1]; }
            if (area < 0) { const r = []; for (let i = p.length - 2; i >= 0; i -= 2) r.push(p[i], p[i + 1]); flat.push(...r); }
            else flat.push(...p);
            flat.push(NaN, NaN);
        }
        if (!flat.length) return;
        this._sync();
        const [c, p] = this._paint('stroke');
        D.canvasFill(this._n, flat, c, 0, p, this._op());
    }
    clip(a, b) {
        const path = a instanceof Path2D ? a : null, rule = (path ? b : a) === 'evenodd' ? 1 : 0;
        const pts = this._flat(this._subsOf(path));
        this._s.clip = (this._s.clip || []).concat([[pts.length ? pts : [0, 0, 0, 0, 0, 0], rule]]);
    }
    isPointInPath(a, b, c) {
        const [x, y] = typeof a === 'object' ? [b, c] : [a, b];
        let inside = false;
        for (const s of this._subsOf(typeof a === 'object' ? a : null))
            for (let i = 0, j = s.length - 2; i < s.length; j = i, i += 2)
                if ((s[i + 1] > y) !== (s[j + 1] > y) && x < (s[j] - s[i]) * (y - s[i + 1]) / (s[j + 1] - s[i + 1]) + s[i]) inside = !inside;
        return inside;
    }
    isPointInStroke(a, b, c) {
        const [x, y] = typeof a === 'object' ? [b, c] : [a, b], [px, py] = this._pt(x, y), w = this._s.lineWidth * this._scale() / 2;
        for (const s of this._subsOf(typeof a === 'object' ? a : null)) {
            const p = s.closed ? s.concat([s[0], s[1]]) : s;
            for (let i = 0; i + 3 < p.length; i += 2) {
                const dx = p[i + 2] - p[i], dy = p[i + 3] - p[i + 1], l = dx * dx + dy * dy;
                const t = l ? Math.max(0, Math.min(1, ((px - p[i]) * dx + (py - p[i + 1]) * dy) / l)) : 0;
                if (Math.hypot(px - p[i] - t * dx, py - p[i + 1] - t * dy) <= w) return true;
            }
        }
        return false;
    }
    fillRect(x, y, w, h) { const keep = [this._sub, this._last]; this._sub = []; this.rect(x, y, w, h); this.fill(); [this._sub, this._last] = keep; }
    strokeRect(x, y, w, h) { const keep = [this._sub, this._last]; this._sub = []; this.rect(x, y, w, h); this.stroke(); [this._sub, this._last] = keep; }
    clearRect(x, y, w, h) {
        const pts = [...this._pt(x, y), ...this._pt(x + w, y), ...this._pt(x + w, y + h), ...this._pt(x, y + h), NaN, NaN];
        if (pts.some(v => !isFinite(v) && v === v)) return;
        this._sync();
        D.canvasFill(this._n, pts, 0xff000000, 0, undefined, 2);       // destination-out a piena opacita'
    }
    // testo
    measureText(t) {
        const f = pickFont(this._s.font), w = D.textWidth(String(t), f), h = (fontHeights || D.fontHeights())[f];
        return { width: w, actualBoundingBoxLeft: 0, actualBoundingBoxRight: w, actualBoundingBoxAscent: h * 0.75, actualBoundingBoxDescent: h * 0.25,
                 fontBoundingBoxAscent: h * 0.8, fontBoundingBoxDescent: h * 0.2, emHeightAscent: h * 0.8, emHeightDescent: h * 0.2, alphabeticBaseline: 0 };
    }
    fillText(t, x, y, max) { this._text(t, x, y, 'fill'); }
    strokeText(t, x, y, max) { this._text(t, x, y, 'stroke'); }
    _text(t, x, y, kind) {
        t = String(t).replace(/[\n\r\t]/g, ' ');
        const f = pickFont(this._s.font), w = D.textWidth(t, f), h = (fontHeights || D.fontHeights())[f];
        const al = this._s.textAlign, bl = this._s.textBaseline;
        let dx = al === 'center' ? -w / 2 : al === 'right' || al === 'end' ? -w : 0;
        let dy = bl === 'top' || bl === 'hanging' ? 0 : bl === 'middle' ? -h / 2 : bl === 'bottom' || bl === 'ideographic' ? -h : -h * 0.78;
        const [px, py] = this._pt(x, y);
        this._sync();
        const [c, p] = this._paint(kind);
        D.canvasText(this._n, t, px + dx, py + dy, c, f, p, this._op());
    }
    // immagini e pixel
    drawImage(img, ...a) {
        if (!img || !img._n) return;
        const [iw, ih] = D.imageSize(img._n);
        if (!iw || !ih) return;
        let sx = 0, sy = 0, sw = iw, sh = ih, dx, dy, dw, dh;
        if (a.length >= 8) [sx, sy, sw, sh, dx, dy, dw, dh] = a;
        else if (a.length >= 4) [dx, dy, dw, dh] = a;
        else { [dx, dy] = a; dw = iw; dh = ih; }
        this._sync();
        D.canvasDraw(this._n, img._n, sx, sy, sw, sh, dx, dy, dw, dh, Math.round(this._s.alpha * 255), this._s.m, this._op(), this._s.smoothing !== false);
    }
    createImageData(w, h) { return w instanceof ImageData ? new ImageData(w.width, w.height) : new ImageData(Math.abs(w | 0), Math.abs(h | 0)); }
    getImageData(x, y, w, h) {
        const b = D.canvasGet(this._n, x | 0, y | 0, w | 0, h | 0);
        return new ImageData(new Uint8ClampedArray(b.buffer, b.byteOffset, b.byteLength), w | 0, h | 0);
    }
    putImageData(img, x, y) {
        const d = img.data;
        D.canvasPut(this._n, new Uint8Array(d.buffer, d.byteOffset, d.byteLength), x | 0, y | 0, img.width, img.height);
    }
    createLinearGradient(x0, y0, x1, y1) { return new CanvasGradient(1, [+x0, +y0, +x1, +y1]); }
    createRadialGradient(x0, y0, r0, x1, y1, r1) {
        if (r0 < 0 || r1 < 0) throw new DOMException('negative radius', 'IndexSizeError');
        return new CanvasGradient(2, [+x0, +y0, +r0, +x1, +y1, +r1]);
    }
    createConicGradient(a, x, y) { return new CanvasGradient(3, [+a, +x, +y]); }
    createPattern(img, rep) {
        if (img instanceof ImageData) {                  // un canvas nascosto con quei pixel
            const c = document.createElement('canvas');
            c.width = img.width; c.height = img.height;
            c.getContext('2d').putImageData(img, 0, 0);
            img = c;
        }
        return img && img._n ? new CanvasPattern(img, rep) : null;
    }
    drawFocusIfNeeded() {}
    scrollPathIntoView() {}
}
Object.assign(CanvasRenderingContext2D.prototype, pathMethods);
Object.defineProperty(CanvasRenderingContext2D.prototype, 'globalCompositeOperation', {
    get() { return this._s.comp; }, set(v) { if (String(v) in COMP) this._s.comp = String(v); }, configurable: true });
for (const [k, key] of [['textAlign'], ['textBaseline'], ['lineCap'], ['lineJoin'], ['miterLimit'], ['lineDashOffset', 'dashOffset'],
                        ['imageSmoothingEnabled', 'smoothing'], ['shadowColor'], ['shadowBlur'],
                        ['shadowOffsetX'], ['shadowOffsetY'], ['filter'], ['direction'], ['letterSpacing'], ['fontKerning'], ['imageSmoothingQuality']])
    Object.defineProperty(CanvasRenderingContext2D.prototype, k, { get() { return this._s[key || k]; }, set(v) { this._s[key || k] = v; }, configurable: true });

class HTMLCanvasElement extends HTMLElement {
    get width() { const v = parseInt(this.getAttribute('width')); return v >= 0 ? v : 300; }
    set width(v) { this.setAttribute('width', String(Math.max(0, v | 0))); }
    get height() { const v = parseInt(this.getAttribute('height')); return v >= 0 ? v : 150; }
    set height(v) { this.setAttribute('height', String(Math.max(0, v | 0))); }
    setAttribute(k, v) {
        super.setAttribute(k, v);
        k = String(k).toLowerCase();
        if (k === 'width' || k === 'height') { D.canvasSize(this._n, this.width, this.height); if (this._ctx) this._ctx._reset(); }
    }
    getContext(type) {
        if (type !== '2d') return null;
        return this._ctx || (this._ctx = new CanvasRenderingContext2D(this));
    }
    _png() {
        const w = this.width, h = this.height;
        if (!w || !h) return null;
        const b = D.canvasGet(this._n, 0, 0, w, h);
        return pngEncode(w, h, b);
    }
    toDataURL() { const p = this._png(); return p ? 'data:image/png;base64,' + bytesToBase64(p) : 'data:,'; }
    toBlob(cb) { const p = this._png(); setTimeout(() => cb(p ? new Blob([p], { type: 'image/png' }) : null), 0); }
    captureStream() { return null; }
    transferControlToOffscreen() { throw new DOMException('not supported', 'NotSupportedError'); }
}

// ---------- rete: fetch e XMLHttpRequest ----------
class Headers {
    constructor(init) {
        this._m = new Map();
        if (init instanceof Headers) init.forEach((v, k) => this.append(k, v));
        else if (Array.isArray(init)) for (const [k, v] of init) this.append(k, v);
        else if (init && typeof init === 'object') for (const k of Object.keys(init)) this.append(k, init[k]);
    }
    append(k, v) { k = String(k).toLowerCase(); v = String(v).trim(); const o = this._m.get(k); this._m.set(k, o === undefined ? v : o + ', ' + v); }
    set(k, v) { this._m.set(String(k).toLowerCase(), String(v).trim()); }
    get(k) { const v = this._m.get(String(k).toLowerCase()); return v === undefined ? null : v; }
    getSetCookie() { return []; }
    has(k) { return this._m.has(String(k).toLowerCase()); }
    delete(k) { this._m.delete(String(k).toLowerCase()); }
    forEach(f, self) { for (const [k, v] of [...this._m].sort()) f.call(self, v, k, this); }
    keys() { return [...this._m.keys()].sort()[Symbol.iterator](); }
    values() { return [...this._m].sort().map(x => x[1])[Symbol.iterator](); }
    entries() { return [...this._m].sort()[Symbol.iterator](); }
    [Symbol.iterator]() { return this.entries(); }
}
function parseHeaders(text) {
    const h = new Headers();
    const lines = String(text).split(/\r?\n/);
    for (let i = 1; i < lines.length; i++) {
        const k = lines[i].indexOf(':');
        if (k > 0 && !/^set-cookie2?$/i.test(lines[i].slice(0, k).trim())) h.append(lines[i].slice(0, k).trim(), lines[i].slice(k + 1));
    }
    return h;
}
const statusTexts = { 200: 'OK', 201: 'Created', 204: 'No Content', 301: 'Moved Permanently', 302: 'Found', 304: 'Not Modified', 400: 'Bad Request', 401: 'Unauthorized', 403: 'Forbidden', 404: 'Not Found', 429: 'Too Many Requests', 500: 'Internal Server Error', 502: 'Bad Gateway', 503: 'Service Unavailable' };
// il corpo di una richiesta: byte e tipo
function bodyOf(body) {
    if (body == null) return [null, null];
    if (typeof body === 'string') return [D.encode(body), 'text/plain;charset=UTF-8'];
    if (body instanceof URLSearchParams) return [D.encode(body.toString()), 'application/x-www-form-urlencoded;charset=UTF-8'];
    if (body instanceof FormData) {
        const b = '----TiglioForm' + Math.random().toString(16).slice(2), parts = [];
        for (const [k, v] of body._l) {
            const name = k.replace(/"/g, '%22');
            if (v instanceof Blob) {
                parts.push(D.encode('--' + b + '\r\nContent-Disposition: form-data; name="' + name + '"; filename="' + String(v.name || 'blob').replace(/"/g, '%22') +
                    '"\r\nContent-Type: ' + (v.type || 'application/octet-stream') + '\r\n\r\n'), v._b, D.encode('\r\n'));
            } else parts.push(D.encode('--' + b + '\r\nContent-Disposition: form-data; name="' + name + '"\r\n\r\n' + v + '\r\n'));
        }
        parts.push(D.encode('--' + b + '--\r\n'));
        return [joinBytes(parts), 'multipart/form-data; boundary=' + b];
    }
    if (body instanceof Blob) return [body._b, body.type || null];
    if (body instanceof ArrayBuffer || ArrayBuffer.isView(body)) return [bytesOf(body).slice(), null];
    if (body instanceof ReadableStream) return [new Uint8Array(0), null];
    return [D.encode(String(body)), 'text/plain;charset=UTF-8'];
}
function absoluteURL(u) {
    const href = new URLish(String(u), D.url()).href;
    return href.replace(/[^\x21-\x7e]+/g, m => { try { return encodeURIComponent(m); } catch (e) { return ''; } });
}
const requests = new Map();
let requestSeq = 0;
// manda la richiesta al browser; done(status, headersText, bytes, url) arriva dopo, status 0 se la rete non risponde
function send(method, url, headers, bytes, done) {
    const id = ++requestSeq;
    let text = '';
    headers.forEach((v, k) => { text += k + ': ' + String(v).replace(/[\r\n]/g, ' ') + '\r\n'; });
    if (!/^https?:/i.test(url) || !D.request(id, method, url, text, bytes)) {
        setTimeout(() => done(0, '', new Uint8Array(0), url), 0);
        return 0;
    }
    requests.set(id, done);
    return id;
}
function dataURL(url) {                         // data:... senza rete
    const m = /^data:([^,]*?)(;base64)?,(.*)$/s.exec(url);
    if (!m) return null;
    let bytes;
    if (m[2]) { const s = G.atob(m[3]); bytes = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) bytes[i] = s.charCodeAt(i); }
    else bytes = D.encode(decodeURIComponent(m[3]));
    return [m[1] || 'text/plain;charset=US-ASCII', bytes];
}

class Body {
    _take() {
        if (this.bodyUsed) return Promise.reject(new TypeError('Body has already been consumed.'));
        this.bodyUsed = true;
        return Promise.resolve(this._bytes || new Uint8Array(0));
    }
    text() { return this._take().then(b => new TextDecoder().decode(b)); }
    json() { return this.text().then(JSON.parse); }
    arrayBuffer() { return this._take().then(b => b.slice().buffer); }
    bytes() { return this._take().then(b => b.slice()); }
    blob() { return this._take().then(b => new Blob([b], { type: this.headers.get('content-type') || '' })); }
    formData() { return this.text().then(t => { const f = new FormData(); new URLSearchParams(t).forEach((v, k) => f.append(k, v)); return f; }); }
    get body() {
        if (!this._bytes) return null;
        const b = this._bytes, self = this;
        return new ReadableStream({ start(c) { self.bodyUsed = true; c.enqueue(b); c.close(); } });
    }
}
class Request extends Body {
    constructor(input, init) {
        super();
        init = init || {};
        const from = input instanceof Request ? input : null;
        this.url = from ? from.url : absoluteURL(input);
        this.method = String(init.method || (from ? from.method : 'GET')).toUpperCase();
        this.headers = new Headers(init.headers || (from ? from.headers : undefined));
        this.signal = init.signal || (from ? from.signal : null);
        this.credentials = init.credentials || 'same-origin';
        this.mode = init.mode || 'cors';
        this.cache = init.cache || 'default';
        this.redirect = init.redirect || 'follow';
        this.referrer = 'about:client';
        this.bodyUsed = false;
        const [b, type] = init.body !== undefined ? bodyOf(init.body) : [from ? from._bytes : null, null];
        this._bytes = b;
        if (type && !this.headers.has('content-type')) this.headers.set('content-type', type);
    }
    clone() { const r = new Request(this); r._bytes = this._bytes; return r; }
}
class Response extends Body {
    constructor(body, init) {
        super();
        init = init || {};
        this.status = init.status === undefined ? 200 : init.status;
        this.statusText = init.statusText !== undefined ? String(init.statusText) : statusTexts[this.status] || '';
        this.headers = init.headers instanceof Headers ? init.headers : new Headers(init.headers);
        this.type = 'basic';
        this.url = '';
        this.redirected = false;
        this.bodyUsed = false;
        const [b, type] = bodyOf(body);
        this._bytes = b;
        if (type && !this.headers.has('content-type')) this.headers.set('content-type', type);
    }
    get ok() { return this.status >= 200 && this.status < 300; }
    clone() { const r = new Response(null, { status: this.status, statusText: this.statusText, headers: new Headers(this.headers) }); r._bytes = this._bytes; r.url = this.url; r.redirected = this.redirected; return r; }
    static json(data, init) { const r = new Response(JSON.stringify(data), init); r.headers.set('content-type', 'application/json'); return r; }
    static error() { const r = new Response(null, { status: 0 }); r.type = 'error'; return r; }
    static redirect(url, status) { return new Response(null, { status: status || 302, headers: { location: String(url) } }); }
}

class AbortSignal extends EventTarget {
    constructor() { super(); this.aborted = false; this.reason = undefined; this.onabort = null; }
    throwIfAborted() { if (this.aborted) throw this.reason; }
    _abort(reason) {
        if (this.aborted) return;
        this.aborted = true;
        this.reason = reason === undefined ? new DOMException('signal is aborted without reason', 'AbortError') : reason;
        this.dispatchEvent(new Event('abort'));
    }
    static abort(reason) { const s = new AbortSignal(); s._abort(reason); return s; }
    static timeout(ms) { const s = new AbortSignal(); setTimeout(() => s._abort(new DOMException('signal timed out', 'TimeoutError')), ms); return s; }
    static any(list) { const s = new AbortSignal(); for (const x of list) { if (x.aborted) { s._abort(x.reason); break; } x.addEventListener('abort', () => s._abort(x.reason)); } return s; }
}
class AbortController {
    constructor() { this.signal = new AbortSignal(); }
    abort(reason) { this.signal._abort(reason); }
}

function fetch(input, init) {
    return new Promise((resolve, reject) => {
        let req;
        try { req = new Request(input, init); } catch (e) { reject(new TypeError(e.message)); return; }
        const sig = req.signal;
        if (sig && sig.aborted) { reject(sig.reason); return; }
        if (/^data:/i.test(req.url)) {
            const d = dataURL(req.url);
            if (!d) { reject(new TypeError('Failed to fetch')); return; }
            const r = new Response(null, { status: 200, headers: { 'content-type': d[0] } });
            r._bytes = d[1]; r.url = req.url;
            resolve(r);
            return;
        }
        if (/^blob:/i.test(req.url)) {
            const b = blobURLs.get(req.url);
            if (!b) { reject(new TypeError('Failed to fetch')); return; }
            const r = new Response(b, { status: 200 });
            r.url = req.url;
            resolve(r);
            return;
        }
        let done = false;
        const id = send(req.method, req.url, req.headers, req._bytes, (status, head, bytes, url) => {
            if (done) return;
            done = true;
            if (!status) { reject(new TypeError('Failed to fetch')); return; }
            const r = new Response(null, { status, statusText: (/^\S+\s+\d+\s+([^\r\n]*)/.exec(head) || [])[1], headers: parseHeaders(head) });
            r._bytes = req.method === 'HEAD' ? null : bytes;
            r.url = url || req.url;
            r.redirected = !!url && url !== req.url;
            resolve(r);
        });
        if (sig) sig.addEventListener('abort', () => { if (!done) { done = true; requests.delete(id); reject(sig.reason); } });
    });
}

class XMLHttpRequestEventTarget extends EventTarget {}
class XMLHttpRequest extends XMLHttpRequestEventTarget {
    constructor() {
        super();
        this.readyState = 0; this.status = 0; this.statusText = ''; this.responseURL = '';
        this.responseType = ''; this.timeout = 0; this.withCredentials = false;
        this.upload = new XMLHttpRequestEventTarget();
        this._h = new Headers(); this._rh = new Headers(); this._head = ''; this._bytes = null;
    }
    _state(n) { this.readyState = n; this.dispatchEvent(new Event('readystatechange')); }
    _progress(type) { const e = new Event(type); e.lengthComputable = !!this._bytes; e.loaded = e.total = this._bytes ? this._bytes.length : 0; this.dispatchEvent(e); }
    open(method, url, async) {
        if (async === false) D.log('Avviso: XMLHttpRequest sincrono non e\' possibile in Tiglio, diventa asincrono');
        this._m = String(method).toUpperCase();
        this._u = absoluteURL(url);
        this._h = new Headers(); this._rh = new Headers(); this._bytes = null; this._head = '';
        this.status = 0; this.statusText = ''; this._sent = false; this._id = 0;
        this._state(1);
    }
    setRequestHeader(k, v) { if (this.readyState !== 1 || this._sent) throw new DOMException('The object\'s state must be OPENED.', 'InvalidStateError'); this._h.append(k, v); }
    overrideMimeType(t) { this._mime = t; }
    send(body) {
        if (this.readyState !== 1 || this._sent) throw new DOMException('The object\'s state must be OPENED.', 'InvalidStateError');
        this._sent = true;
        const [bytes, type] = this._m === 'GET' || this._m === 'HEAD' ? [null, null] : bodyOf(body);
        if (type && !this._h.has('content-type')) this._h.set('content-type', type);
        this._progress('loadstart');
        if (this.timeout > 0) this._timer = setTimeout(() => this._finish(-1), this.timeout);
        this._id = send(this._m, this._u, this._h, bytes, (status, head, b, url) => {
            if (!status) { this._finish(0); return; }
            this.status = status;
            this.statusText = (/^\S+\s+\d+\s+([^\r\n]*)/.exec(head) || [])[1] || statusTexts[status] || '';
            this._head = head; this._rh = parseHeaders(head); this._bytes = b; this.responseURL = url || this._u;
            this._state(2); this._state(3); this._progress('progress');
            this._finish(1);
        });
    }
    _finish(ok) {
        if (this._ended) return;
        this._ended = true;
        clearTimeout(this._timer);
        requests.delete(this._id);
        if (ok <= 0) { this.status = 0; this._bytes = null; }
        this._state(4);
        this._progress(ok > 0 ? 'load' : ok < 0 ? 'timeout' : ok === 0 && this._aborted ? 'abort' : 'error');
        this._progress('loadend');
    }
    abort() { if (this._sent && !this._ended) { this._aborted = true; this._finish(0); } this.readyState = 0; }
    getResponseHeader(k) { return this.readyState >= 2 ? this._rh.get(k) : null; }
    getAllResponseHeaders() { let s = ''; this._rh.forEach((v, k) => { s += k + ': ' + v + '\r\n'; }); return s; }
    get responseText() {
        if (this.responseType && this.responseType !== 'text') throw new DOMException('responseText needs responseType \'\' or \'text\'', 'InvalidStateError');
        return this._bytes ? new TextDecoder().decode(this._bytes) : '';
    }
    get response() {
        const t = this.responseType;
        if (!t || t === 'text') return this.readyState >= 3 ? this.responseText : '';
        if (this.readyState !== 4 || !this._bytes) return null;
        if (t === 'json') { try { return JSON.parse(new TextDecoder().decode(this._bytes)); } catch (e) { return null; } }
        if (t === 'arraybuffer') return this._bytes.slice().buffer;
        if (t === 'blob') return new Blob([this._bytes], { type: this._rh.get('content-type') || '' });
        if (t === 'document') return new DOMParser().parseFromString(new TextDecoder().decode(this._bytes), 'text/html');
        return null;
    }
    get responseXML() { return this.responseType === 'document' ? this.response : null; }
}
Object.assign(XMLHttpRequest, { UNSENT: 0, OPENED: 1, HEADERS_RECEIVED: 2, LOADING: 3, DONE: 4 });

const blobURLs = new Map();
let blobSeq = 0;
URLish.createObjectURL = b => { const u = 'blob:' + new URLish(D.url()).origin + '/' + (++blobSeq); blobURLs.set(u, b); return u; };
URLish.revokeObjectURL = u => { blobURLs.delete(u); };
URLish.canParse = (u, b) => { try { new URLish(u, b); return true; } catch (e) { return false; } };
URLish.parse = (u, b) => { try { return new URLish(u, b); } catch (e) { return null; } };

const crypto = {
    getRandomValues(a) {
        if (!ArrayBuffer.isView(a) || a instanceof Float32Array || a instanceof Float64Array) throw new TypeError('getRandomValues: integer array needed');
        if (a.byteLength > 65536) throw new DOMException('getRandomValues: at most 65536 bytes', 'QuotaExceededError');
        D.random(new Uint8Array(a.buffer, a.byteOffset, a.byteLength));
        return a;
    },
    randomUUID() {
        const b = crypto.getRandomValues(new Uint8Array(16));
        b[6] = b[6] & 15 | 64; b[8] = b[8] & 63 | 128;
        const h = [...b].map(x => x.toString(16).padStart(2, '0')).join('');
        return h.slice(0, 8) + '-' + h.slice(8, 12) + '-' + h.slice(12, 16) + '-' + h.slice(16, 20) + '-' + h.slice(20);
    },
    subtle: undefined,
};

// copia profonda per structuredClone (senza funzioni ne' nodi, come nei browser)
function cloneDeep(v, seen) {
    if (v === null || typeof v !== 'object') {
        if (typeof v === 'function' || typeof v === 'symbol') throw new DOMException('could not be cloned', 'DataCloneError');
        return v;
    }
    if (seen.has(v)) return seen.get(v);
    let out;
    if (v instanceof Date) out = new Date(v.getTime());
    else if (v instanceof RegExp) out = new RegExp(v.source, v.flags);
    else if (v instanceof ArrayBuffer) out = v.slice(0);
    else if (ArrayBuffer.isView(v)) out = new v.constructor(v);
    else if (v instanceof Blob) out = v;
    else if (v instanceof Node) throw new DOMException('could not be cloned', 'DataCloneError');
    else if (v instanceof Map) { out = new Map(); seen.set(v, out); for (const [k, x] of v) out.set(cloneDeep(k, seen), cloneDeep(x, seen)); return out; }
    else if (v instanceof Set) { out = new Set(); seen.set(v, out); for (const x of v) out.add(cloneDeep(x, seen)); return out; }
    else if (Array.isArray(v)) { out = []; seen.set(v, out); v.forEach((x, i) => { out[i] = cloneDeep(x, seen); }); return out; }
    else if (v instanceof Error) { out = new Error(v.message); out.name = v.name; }
    else { out = {}; seen.set(v, out); for (const k of Object.keys(v)) out[k] = cloneDeep(v[k], seen); return out; }
    seen.set(v, out);
    return out;
}

// mappa degli import (<script type=importmap>) e risoluzione dei moduli
const importMap = { imports: {}, scopes: {} };
function mapSpecifier(spec, table) {
    if (!table) return null;
    if (Object.prototype.hasOwnProperty.call(table, spec)) return table[spec];
    let best = '';
    for (const k of Object.keys(table)) if (k.endsWith('/') && spec.startsWith(k) && k.length > best.length) best = k;
    return best ? table[best] + spec.slice(best.length) : null;
}
function resolveModule(spec, base) {
    spec = String(spec);
    const urlLike = /^(\/|\.\/|\.\.\/)/.test(spec) || /^[a-z][a-z0-9+.-]*:/i.test(spec);
    let target = null;
    const key = urlLike ? new URLish(spec, base).href : spec;
    for (const scope of Object.keys(importMap.scopes).sort((a, b) => b.length - a.length))
        if (base.startsWith(scope) && (target = mapSpecifier(key, importMap.scopes[scope]))) break;
    if (!target) target = mapSpecifier(key, importMap.imports);
    if (target) return absoluteURL(target);
    if (!urlLike) return null;
    return absoluteURL(key);
}

// ---------- messaggi, WebSocket, worker ----------
class MessageEvent extends Event {
    constructor(t, i) { super(t, i); i = i || {}; this.data = i.data; this.origin = i.origin || ''; this.lastEventId = i.lastEventId || ''; this.source = i.source || null; this.ports = i.ports || []; }
}
class ErrorEvent extends Event {
    constructor(t, i) { super(t, i); i = i || {}; this.message = i.message || ''; this.filename = i.filename || ''; this.lineno = i.lineno || 0; this.colno = i.colno || 0; this.error = i.error; }
}
class CloseEvent extends Event {
    constructor(t, i) { super(t, i); i = i || {}; this.code = i.code || 0; this.reason = i.reason || ''; this.wasClean = !!i.wasClean; }
}
// copia per postMessage: testo JSON con etichette, cosi' passa da un contesto all'altro
function latin(b) { let s = ''; for (let i = 0; i < b.length; i += 8192) s += String.fromCharCode.apply(null, b.subarray(i, i + 8192)); return s; }
function unlatin(s) { const b = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i); return b; }
function serialize(v) {
    const seen = new Map();
    let next = 0;
    const enc = x => {
        if (x === undefined) return ['u'];
        if (x === null || typeof x === 'boolean' || typeof x === 'string') return x;
        if (typeof x === 'number') return Number.isFinite(x) && !Object.is(x, -0) ? x : ['n', Object.is(x, -0) ? '-0' : String(x)];
        if (typeof x === 'bigint') return ['g', x.toString()];
        if (typeof x !== 'object') throw new DOMException(String(x) + ' could not be cloned.', 'DataCloneError');
        if (seen.has(x)) return ['@', seen.get(x)];
        const id = next++;
        seen.set(x, id);
        if (x instanceof Date) return ['d', id, x.getTime()];
        if (x instanceof RegExp) return ['r', id, x.source, x.flags];
        if (x instanceof ArrayBuffer) return ['b', id, latin(new Uint8Array(x))];
        if (ArrayBuffer.isView(x)) return ['t', id, x.constructor.name, latin(new Uint8Array(x.buffer, x.byteOffset, x.byteLength))];
        if (x instanceof File) return ['F', id, x.name, x.type, latin(x._b)];
        if (x instanceof Blob) return ['B', id, x.type, latin(x._b)];
        if (x instanceof Map) return ['m', id, [...x].map(([k, y]) => [enc(k), enc(y)])];
        if (x instanceof Set) return ['s', id, [...x].map(enc)];
        if (x instanceof Error) return ['e', id, x.name, x.message, x.stack || ''];
        if (x instanceof EventTarget || x instanceof Event || x instanceof Promise || x instanceof WeakMap || x instanceof WeakSet)
            throw new DOMException('An object could not be cloned.', 'DataCloneError');
        if (x instanceof Boolean || x instanceof Number || x instanceof String) return ['w', id, typeof x.valueOf(), enc(x.valueOf())];
        if (Array.isArray(x)) return ['a', id, Array.from(x, enc)];
        return ['o', id, Object.keys(x).map(k => [k, enc(x[k])])];
    };
    return JSON.stringify(enc(v));
}
function deserialize(text) {
    const refs = [];
    const dec = x => {
        if (!Array.isArray(x)) return x;
        switch (x[0]) {
        case 'u': return undefined;
        case 'n': return x[1] === '-0' ? -0 : Number(x[1]);
        case 'g': return BigInt(x[1]);
        case '@': return refs[x[1]];
        case 'd': return refs[x[1]] = new Date(x[2]);
        case 'r': return refs[x[1]] = new RegExp(x[2], x[3]);
        case 'b': return refs[x[1]] = unlatin(x[2]).buffer;
        case 't': {
            const b = unlatin(x[3]), C = G[x[2]];
            if (x[2] === 'DataView') return refs[x[1]] = new DataView(b.buffer);
            return refs[x[1]] = typeof C === 'function' && C.BYTES_PER_ELEMENT ? new C(b.buffer, 0, b.length / C.BYTES_PER_ELEMENT) : b;
        }
        case 'F': return refs[x[1]] = new File([unlatin(x[4])], x[2], { type: x[3] });
        case 'B': return refs[x[1]] = new Blob([unlatin(x[3])], { type: x[2] });
        case 'm': { const m = refs[x[1]] = new Map(); for (const [k, y] of x[2]) m.set(dec(k), dec(y)); return m; }
        case 's': { const s = refs[x[1]] = new Set(); for (const y of x[2]) s.add(dec(y)); return s; }
        case 'e': {
            const C = typeof G[x[2]] === 'function' && (G[x[2]] === Error || G[x[2]].prototype instanceof Error) ? G[x[2]] : Error;
            const e = refs[x[1]] = new C(x[3]);
            if (C === Error && x[2] !== 'Error') e.name = x[2];
            e.stack = x[4];
            return e;
        }
        case 'w': return refs[x[1]] = Object(dec(x[3]));
        case 'a': { const a = refs[x[1]] = []; x[2].forEach((y, i) => { a[i] = dec(y); }); return a; }
        case 'o': { const o = refs[x[1]] = {}; for (const [k, y] of x[2]) o[k] = dec(y); return o; }
        }
        return null;
    };
    return dec(JSON.parse(text));
}

// MessageChannel e BroadcastChannel dentro lo stesso contesto
class MessagePort extends EventTarget {
    constructor() { super(); this._other = null; this._open = false; this._queue = []; this.onmessage = null; this.onmessageerror = null; }
    postMessage(v) {
        const o = this._other, s = serialize(v);
        if (!o) return;
        setTimeout(() => o._deliver(s), 0);
    }
    _deliver(s) {
        if (!this._open && !this.onmessage) { this._queue.push(s); return; }
        this.dispatchEvent(new MessageEvent('message', { data: deserialize(s) }));
    }
    start() { this._open = true; const q = this._queue; this._queue = []; for (const s of q) this._deliver(s); }
    close() { if (this._other) this._other._other = null; this._other = null; }
    set onmessage(f) { this._onm = f; if (f) this.start(); }
    get onmessage() { return this._onm || null; }
}
class MessageChannel {
    constructor() { this.port1 = new MessagePort(); this.port2 = new MessagePort(); this.port1._other = this.port2; this.port2._other = this.port1; }
}
const channels = new Map();
class BroadcastChannel extends EventTarget {
    constructor(name) { super(); this.name = String(name); this.onmessage = null; (channels.get(this.name) || channels.set(this.name, new Set()).get(this.name)).add(this); }
    postMessage(v) { const s = serialize(v); for (const c of channels.get(this.name) || []) if (c !== this) setTimeout(() => c.dispatchEvent(new MessageEvent('message', { data: deserialize(s) })), 0); }
    close() { const set = channels.get(this.name); if (set) set.delete(this); }
}

// WebSocket: la connessione la tiene js.c (src/ws.c), qui gli eventi
const sockets = new Map();
let socketSeq = 0;
class WebSocket extends EventTarget {
    constructor(url, protocols) {
        super();
        let u;
        try { u = new URLish(String(url), D.url()); } catch (e) { throw new DOMException("Failed to construct 'WebSocket': The URL '" + url + "' is invalid.", 'SyntaxError'); }
        let href = u.href;
        if (u.protocol === 'http:' || u.protocol === 'https:') href = 'ws' + href.slice(4);
        if (!/^wss?:\/\//.test(href)) throw new DOMException("Failed to construct 'WebSocket': The URL's scheme must be either 'ws' or 'wss'.", 'SyntaxError');
        if (href.includes('#')) throw new DOMException("Failed to construct 'WebSocket': The URL contains a fragment identifier.", 'SyntaxError');
        protocols = protocols === undefined ? [] : typeof protocols === 'string' ? [protocols] : [...protocols].map(String);
        this.url = href;
        this.readyState = 0;
        this.protocol = '';
        this.extensions = '';
        this.binaryType = 'blob';
        this.onopen = this.onmessage = this.onclose = this.onerror = null;
        this._id = ++socketSeq;
        sockets.set(this._id, this);
        if (!D.wsOpen(this._id, href, protocols.join(', '))) setTimeout(() => G.__tiglio.ws(this._id, 'close', 1006, '', false), 0);
    }
    get bufferedAmount() { return this.readyState === 1 ? D.wsBuffered(this._id) : 0; }
    send(data) {
        if (this.readyState === 0) throw new DOMException("Failed to execute 'send' on 'WebSocket': Still in CONNECTING state.", 'InvalidStateError');
        if (this.readyState !== 1) return;
        if (typeof data === 'string') D.wsSend(this._id, D.encode(data), 1);
        else D.wsSend(this._id, bytesOf(data instanceof Blob || ArrayBuffer.isView(data) || data instanceof ArrayBuffer ? data : String(data)), typeof data === 'object' ? 0 : 1);
    }
    close(code, reason) {
        if (code !== undefined && code !== 1000 && !(code >= 3000 && code <= 4999))
            throw new DOMException("Failed to execute 'close' on 'WebSocket': The close code must be either 1000, or between 3000 and 4999.", 'InvalidAccessError');
        reason = reason === undefined ? '' : String(reason);
        if (D.encode(reason).length > 123) throw new DOMException("Failed to execute 'close' on 'WebSocket': The close reason must not be greater than 123 UTF-8 bytes.", 'SyntaxError');
        if (this.readyState >= 2) return;
        this.readyState = 2;
        D.wsClose(this._id, code === undefined ? 0 : code, reason);
    }
}
Object.assign(WebSocket, { CONNECTING: 0, OPEN: 1, CLOSING: 2, CLOSED: 3 });
Object.assign(WebSocket.prototype, { CONNECTING: 0, OPEN: 1, CLOSING: 2, CLOSED: 3 });
function socketEvent(id, type, a, b, c) {
    const s = sockets.get(id);
    if (!s) return;
    if (type === 'open') {
        s.readyState = 1;
        s.protocol = a || '';
        s.dispatchEvent(new Event('open'));
    } else if (type === 'message') {
        if (s.readyState !== 1) return;
        const data = b ? D.decode(a) : s.binaryType === 'arraybuffer' ? a.slice().buffer : new Blob([a]);
        s.dispatchEvent(new MessageEvent('message', { data, origin: new URLish(s.url).origin }));
    } else if (type === 'close') {
        if (s.readyState === 3) return;
        const was = s.readyState;
        s.readyState = 3;
        sockets.delete(id);
        if (!c && was !== 2) s.dispatchEvent(new Event('error'));
        s.dispatchEvent(new CloseEvent('close', { code: a || 1005, reason: b || '', wasClean: !!c }));
    }
}

// importScripts nei worker non puo' aspettare la rete: gli indirizzi scritti nel codice si scaricano prima
function scriptsUsed(code, base, out, depth) {
    const jobs = [];
    const re = /importScripts\s*\(([^)]*)\)/g;
    let m;
    while ((m = re.exec(code))) {
        const lit = /(['"`])((?:\\.|(?!\1)[^\\])*)\1/g;
        let s;
        while ((s = lit.exec(m[1]))) {
            let u;
            try { u = new URLish(s[2], base.startsWith('blob:') ? D.url() : base).href; } catch (e) { continue; }
            if (out.has(u)) continue;
            out.set(u, null);
            jobs.push(fetchText(u).then(t => { out.set(u, t); if (depth < 3) return scriptsUsed(t, u, out, depth + 1); }, () => out.delete(u)));
        }
    }
    return Promise.all(jobs).then(() => out);
}
function fetchText(u) {
    if (u.startsWith('blob:')) { const b = blobURLs.get(u); return b ? b.text() : Promise.reject(new TypeError('blob not found')); }
    return fetch(u).then(r => { if (!r.ok) throw new TypeError('HTTP ' + r.status); return r.text(); });
}
const workers = new Map();
class Worker extends EventTarget {
    constructor(url, opt) {
        super();
        opt = opt || {};
        let u;
        u = String(url);
        if (!/^(blob|data):/.test(u)) {
            try { u = new URLish(u, D.url()).href; } catch (e) { throw new DOMException("Failed to construct 'Worker': Script at '" + url + "' cannot be accessed.", 'SyntaxError'); }
        }
        this.onmessage = this.onerror = this.onmessageerror = null;
        this._k = 0;
        this._queue = [];
        this._dead = false;
        const module = opt.type === 'module';
        const start = (code, imports) => {
            if (this._dead) return;
            this._k = D.workerNew(u, code === null ? null : code, module, String(opt.name || ''));
            if (!this._k) { this._fail('could not start the worker'); return; }
            workers.set(this._k, this);
            if (imports && imports.size) { const o = {}; for (const [k, v] of imports) if (v !== null) o[k] = v; D.workerPost(this._k, 'i', JSON.stringify(o)); }
            for (const s of this._queue) D.workerPost(this._k, 'm', s);
            this._queue = [];
        };
        if (module && !u.startsWith('blob:') && !u.startsWith('data:')) setTimeout(() => start(null, null), 0);
        else (u.startsWith('data:') ? fetch(u).then(r => r.text()) : fetchText(u))
            .then(code => module ? start(code, null) : scriptsUsed(code, u, new Map(), 0).then(m => start(code, m)))
            .catch(e => this._fail(String(e && e.message || e)));
    }
    _fail(msg) {
        D.log('Errore: Worker: ' + msg);
        this.dispatchEvent(new ErrorEvent('error', { message: msg, cancelable: true }));
    }
    postMessage(v) {
        if (this._dead) return;
        const s = serialize(v);
        if (this._k) D.workerPost(this._k, 'm', s); else this._queue.push(s);
    }
    terminate() {
        this._dead = true;
        if (this._k) { D.workerEnd(this._k); workers.delete(this._k); this._k = 0; }
    }
}
function workerEvent(k, type, text) {
    const w = workers.get(k);
    if (!w) return;
    if (type === 'm') {
        let data;
        try { data = deserialize(text); } catch (e) { w.dispatchEvent(new MessageEvent('messageerror')); return; }
        w.dispatchEvent(new MessageEvent('message', { data }));
    } else if (type === 'e') w.dispatchEvent(new ErrorEvent('error', { message: text, cancelable: true }));
    else if (type === 'x') workers.delete(k);
}

// ---------- finestra ----------
const timers = new Map();
let timerSeq = 0;
function armTimers() { let next = -1; for (const t of timers.values()) if (next < 0 || t.at < next) next = t.at; D.timer(next); }
function addTimer(fn, ms, args, repeat) {
    const id = ++timerSeq;
    ms = Math.max(0, +ms || 0);
    if (typeof fn === 'string') { const code = fn; fn = () => (0, eval)(code); }
    timers.set(id, { fn, args, at: D.now() + Math.max(ms, 4), every: repeat ? Math.max(ms, 10) : 0 });
    armTimers();
    return id;
}
G.setTimeout = (fn, ms, ...a) => addTimer(fn, ms, a, false);
G.setInterval = (fn, ms, ...a) => addTimer(fn, ms, a, true);
G.clearTimeout = G.clearInterval = id => { timers.delete(id); armTimers(); };
G.requestAnimationFrame = fn => addTimer(() => fn(D.now()), 16, [], false);
G.cancelAnimationFrame = G.clearTimeout;
G.requestIdleCallback = fn => addTimer(() => fn({ didTimeout: false, timeRemaining: () => 10 }), 30, [], false);
G.cancelIdleCallback = G.clearTimeout;
G.queueMicrotask = fn => Promise.resolve().then(fn);

// chiamate dal browser comuni a pagina e worker
const common = {
    response(id, status, head, bytes, url) {
        const done = requests.get(id);
        if (!done) return;
        requests.delete(id);
        call(() => done(status, head, bytes, url), G);
    },
    resolve: resolveModule,
    tick() {
        const now = D.now();
        for (const [id, t] of [...timers]) {
            if (t.at > now || !timers.has(id)) continue;
            if (t.every) t.at = now + t.every; else timers.delete(id);
            call(() => t.fn.apply(G, t.args || []), G);
        }
        armTimers();
    },
    ws(id, type, a, b, c) { socketEvent(id, type, a, b, c); },
};
const consoleOut = level => (...a) => D.log((level ? level + ': ' : '') + a.map(x => {
    if (typeof x === 'string') return x;
    if (x instanceof Error) return x.name + ': ' + x.message;
    try { return JSON.stringify(x); } catch (e) { return String(x); }
}).join(' '));
const consoleObj = { log: consoleOut(''), info: consoleOut(''), debug: consoleOut(''), warn: consoleOut('Avviso'), error: consoleOut('Errore'),
               trace() {}, group() {}, groupCollapsed() {}, groupEnd() {}, table: consoleOut(''), time() {}, timeEnd() {}, assert(c, ...a) { if (!c) consoleOut('Assert')(...a); }, dir: consoleOut(''), count() {} };
const atob = s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; let o = '', b = 0, n = 0; for (const ch of String(s).replace(/[^A-Za-z0-9+/]/g, '')) { b = b << 6 | c.indexOf(ch); n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode(b >> n & 255); } } return o; };
const btoa = s => { const c = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; let o = ''; s = String(s); for (let i = 0; i < s.length; i += 3) { const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), d = s.charCodeAt(i + 2), v = a << 16 | (b || 0) << 8 | (d || 0); o += c[v >> 18 & 63] + c[v >> 12 & 63] + (i + 1 < s.length ? c[v >> 6 & 63] : '=') + (i + 2 < s.length ? c[v & 63] : '='); } return o; };
const shared = {
    console: consoleObj, atob, btoa,
    performance: { now: () => D.now(), timeOrigin: Date.now(), mark() {}, measure() {}, getEntriesByType: () => [], getEntriesByName: () => [] },
    Event, CustomEvent, ErrorEvent, MessageEvent, CloseEvent, ProgressEvent: Event, PromiseRejectionEvent: Event, EventTarget,
    URL: URLish, URLSearchParams,
    fetch, XMLHttpRequest, XMLHttpRequestEventTarget, Headers, Request, Response, AbortController, AbortSignal, DOMException,
    TextEncoder, TextDecoder, Blob, File, FileReader, FormData, ReadableStream, crypto, ImageData, Path2D,
    WebSocket, MessageChannel, MessagePort, BroadcastChannel,
    structuredClone: v => cloneDeep(v, new Map()),
};

// ---------- un worker: niente documento, i messaggi passano da js.c ----------
if (WORKER) {
    const scripts = new Map();
    const here = () => new URLish(D.url());
    const loc = {};
    for (const k of ['href', 'protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'origin'])
        Object.defineProperty(loc, k, { get: () => { try { return here()[k]; } catch (e) { return k === 'href' ? D.url() : ''; } }, enumerable: true });
    loc.toString = () => D.url();
    Object.assign(G, shared, {
        self: G, globalThis: G, location: loc, name: D.name(),
        navigator: { userAgent: 'TiglioOS/0.12 (hobby OS)', language: 'it-IT', languages: ['it-IT', 'it', 'en'], platform: 'Tiglio', onLine: true, hardwareConcurrency: 1 },
        onmessage: null, onmessageerror: null, onerror: null,
        postMessage(v) { D.post('m', serialize(v)); },
        close() { D.close(); },
        importScripts(...urls) {
            for (const x of urls) {
                const u = new URLish(String(x), D.url()).href, code = scripts.get(u);
                if (typeof code !== 'string') throw new DOMException("Failed to execute 'importScripts' on 'WorkerGlobalScope': The script at '" + u + "' failed to load.", 'NetworkError');
                (0, eval)(code);
            }
        },
    });
    for (const k of ['addEventListener', 'removeEventListener', 'dispatchEvent']) G[k] = EventTarget.prototype[k];
    G.__tiglio = Object.assign({}, common, {
        message(type, text) {
            if (type === 'i') { for (const [k, v] of Object.entries(JSON.parse(text))) scripts.set(k, v); return; }
            let data;
            try { data = deserialize(text); } catch (e) { G.dispatchEvent(new MessageEvent('messageerror')); return; }
            G.dispatchEvent(new MessageEvent('message', { data }));
        },
    });
    return;
}

const store = () => {
    const m = new Map();
    return new Proxy({
        getItem: k => m.has(String(k)) ? m.get(String(k)) : null,
        setItem: (k, v) => { m.set(String(k), String(v)); },
        removeItem: k => { m.delete(String(k)); },
        clear: () => m.clear(),
        key: i => [...m.keys()][i] || null,
        get length() { return m.size; },
    }, {
        get(t, k) { return k in t ? t[k] : (typeof k === 'string' && m.has(k) ? m.get(k) : undefined); },
        set(t, k, v) { m.set(String(k), String(v)); return true; },
    });
};

const location = {
    get href() { return D.url(); }, set href(v) { D.navigate(String(v)); },
    get protocol() { return new URLish(D.url()).protocol; }, get host() { return new URLish(D.url()).host; },
    get hostname() { return new URLish(D.url()).hostname; }, get port() { return new URLish(D.url()).port; },
    get pathname() { return new URLish(D.url()).pathname; }, get search() { return new URLish(D.url()).search; },
    get hash() { return new URLish(D.url()).hash; }, set hash(v) {},
    get origin() { return new URLish(D.url()).origin; },
    assign(u) { D.navigate(String(u)); }, replace(u) { D.navigate(String(u)); }, reload() { D.navigate(D.url()); },
    toString() { return D.url(); },
};

const document = new Document();

Object.assign(G, shared, {
    window: G, self: G, globalThis: G, top: G, parent: G, frames: G, document, location,
    navigator: { userAgent: 'TiglioOS/0.12 (hobby OS)', language: 'it-IT', languages: ['it-IT', 'it', 'en'], platform: 'Tiglio', vendor: '',
                 onLine: true, cookieEnabled: true, hardwareConcurrency: 1, maxTouchPoints: 0, doNotTrack: '1',
                 sendBeacon: () => false, clipboard: { writeText: () => Promise.resolve() }, mediaDevices: undefined, serviceWorker: undefined },
    history: { length: 1, state: null, pushState(s) { this.state = s; }, replaceState(s) { this.state = s; }, back() {}, forward() {}, go() {} },
    screen: { get width() { return D.viewport()[0]; }, get height() { return D.viewport()[1]; }, availWidth: 1280, availHeight: 800, colorDepth: 24, pixelDepth: 24 },
    devicePixelRatio: 1, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0, name: '', closed: false, isSecureContext: true,
    scrollTo() {}, scrollBy() {}, scroll() {}, focus() {}, blur() {}, print() {}, stop() {}, close() {},
    alert: m => D.log('alert: ' + m), confirm: m => { D.log('confirm: ' + m); return false; }, prompt: () => null,
    open: u => { if (u) D.navigate(String(u)); return null; },
    postMessage(v, target) {                            // a se' stessa (lo usano le librerie al posto di setImmediate)
        const s = serialize(v);
        setTimeout(() => G.dispatchEvent(new MessageEvent('message', { data: deserialize(s), origin: location.origin, source: G })), 0);
    },
    getComputedStyle: el => new Proxy({}, { get(t, k) {
        if (k === 'getPropertyValue') return p => p === 'display' ? D.display(el._n) : '';
        return k === 'display' ? D.display(el._n) : k === 'visibility' ? 'visible' : '';
    } }),
    matchMedia: q => ({ matches: false, media: q, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {}, onchange: null }),
    localStorage: store(), sessionStorage: store(),
    MouseEvent, KeyboardEvent, FocusEvent, InputEvent, UIEvent: Event, PointerEvent: MouseEvent, TouchEvent: Event,
    PopStateEvent: Event, HashChangeEvent: Event, SubmitEvent: Event,
    Worker, SharedWorker: undefined, Node, Element, HTMLElement, HTMLAnchorElement, HTMLImageElement, HTMLInputElement, HTMLFormElement,
    HTMLTemplateElement, HTMLDivElement: HTMLElement, HTMLButtonElement: HTMLInputElement, HTMLSelectElement: HTMLInputElement,
    HTMLTextAreaElement: HTMLInputElement, HTMLScriptElement: HTMLElement, HTMLIFrameElement: HTMLElement, HTMLCanvasElement, CanvasRenderingContext2D, CanvasGradient, CanvasPattern,
    HTMLVideoElement: HTMLElement, HTMLMediaElement: HTMLElement, SVGElement: Element, Text, Comment, Document, DocumentFragment,
    DOMParser,
    CSS: { supports: () => false, escape: s => String(s).replace(/[^a-zA-Z0-9_-]/g, c => '\\' + c) },
    MutationObserver: class { observe() {} disconnect() {} takeRecords() { return []; } },
    ResizeObserver: class { observe() {} unobserve() {} disconnect() {} },
    IntersectionObserver: class { constructor(cb) { this.cb = cb; } observe(el) { const cb = this.cb; setTimeout(() => cb([{ target: el, isIntersecting: true, intersectionRatio: 1 }], this), 0); } unobserve() {} disconnect() {} takeRecords() { return []; } },
    customElements: { define() {}, get() {}, whenDefined: () => Promise.resolve() },
});
for (const [k, i] of [['innerWidth', 0], ['outerWidth', 0], ['innerHeight', 1], ['outerHeight', 1]])
    Object.defineProperty(G, k, { get: () => D.viewport()[i], configurable: true });
for (const k of ['addEventListener', 'removeEventListener', 'dispatchEvent']) G[k] = EventTarget.prototype[k];

// ---------- chiamate dal browser ----------
G.__tiglio = Object.assign({}, common, {
    ready() {
        document.readyState = 'interactive';
        document.dispatchEvent(new Event('readystatechange'));
        document.dispatchEvent(new Event('DOMContentLoaded', { bubbles: true }));
        document.readyState = 'complete';
        document.dispatchEvent(new Event('readystatechange'));
        G.dispatchEvent(new Event('load'));
        G.dispatchEvent(new Event('pageshow'));
    },
    click(n) {
        const el = wrap(n);
        const ev = new MouseEvent('click', { bubbles: true, cancelable: true });
        ev.isTrusted = true;
        el.dispatchEvent(ev);
        G.__tiglio_prevented = ev.defaultPrevented;
    },
    submit(n) {
        const ev = new Event('submit', { bubbles: true, cancelable: true });
        ev.isTrusted = true;
        wrap(n).dispatchEvent(ev);
        G.__tiglio_prevented = ev.defaultPrevented;
    },
    worker: workerEvent,
    importmap(text) {
        try {
            const m = JSON.parse(text), base = D.url();
            for (const [k, v] of Object.entries(m.imports || {})) importMap.imports[k] = new URLish(v, base).href;
            for (const [s, t] of Object.entries(m.scopes || {})) {
                const o = importMap.scopes[new URLish(s, base).href] = {};
                for (const [k, v] of Object.entries(t)) o[k] = new URLish(v, base).href;
            }
        } catch (e) { D.log('Errore nella mappa degli import: ' + e); }
    },
});
})();
