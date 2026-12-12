// The GNU C++ runtime the Mac game imports, natively: GNU libstdc++ 4.2.1's ABI for exactly the names of
// game-imports.txt that libc++ and libc++abi don't export (55 of its 93: the refcounted strings, the tree and
// list bases, locale, ios_base and the string streams with their vtables and VTTs). iOS has no libstdc++, so
// there the app links this and the runtime binds the image's libstdc++ names to it (rc_image.c); on the Mac it
// is off unless the app is built with RC_GNU_STDCXX (tools/ws7/recomp/app/build.sh), and the game keeps using
// /usr/lib/libstdc++.6.dylib.
//
// Written from the ABI, not from libstdc++'s source: the object layouts test/gnu_abi.h pins (the 24-byte
// string _Rep, the 64/80/216/264/352-byte stream objects, their field offsets), the mangled names of the
// import list, the vtable slot order the system library's own vtables show (test/gnu_vtables.c), and the
// behaviour the system library shows to the same calls (test/gnu_stress.cpp, test/abi_test.cpp). The tests
// run each against both libraries.
//
// Compiled with -nostdinc++: these are the plain `std::` names (no std::__1), so nothing of libc++'s headers
// may be visible here. Exceptions and RTTI are libc++abi's, the one C++ runtime of the process; the throws
// that need libc++'s exception classes are in gnu_throw.cpp.
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#pragma clang diagnostic ignored "-Winvalid-offsetof"

extern "C" void rs_gnu_throw_logic_error(const char *) __attribute__((noreturn));
extern "C" void rs_gnu_throw_out_of_range(const char *) __attribute__((noreturn));

namespace std {
typedef unsigned long size_t;
typedef long streamsize;
typedef long long streamoff;

void __throw_length_error(const char *) __attribute__((noreturn));  // gnu_throw.cpp

class exception {  // libc++abi's
public:
    exception() throw() {}
    virtual ~exception() throw();
    virtual const char *what() const throw();
};

template <typename C> struct char_traits {};
template <typename T> class allocator {
public:
    allocator() throw() {}
    allocator(const allocator &) throw() {}
    ~allocator() throw() {}
};

// --- character helpers (char and wchar_t) ---------------------------------------------------------
template <typename C> static size_t ch_len(const C *s) { size_t n = 0; while (s[n] != C()) n++; return n; }
template <typename C> static void ch_copy(C *d, const C *s, size_t n) { if (n) memcpy(d, s, n * sizeof(C)); }
template <typename C> static void ch_move(C *d, const C *s, size_t n) { if (n) memmove(d, s, n * sizeof(C)); }
template <typename C> static void ch_fill(C *d, size_t n, C c) { for (size_t i = 0; i < n; i++) d[i] = c; }

// --- COW basic_string -----------------------------------------------------------------------------
// One pointer to the characters; the 24-byte _Rep sits right before them. _M_refcount: 0 sole owner,
// >0 shared, -1 leaked (unshareable). The shared empty rep is never counted or freed.
template <typename C, typename Tr = char_traits<C>, typename A = allocator<C> >
class basic_string {
public:
    static const size_t npos = (size_t)-1;
    struct _Rep {
        size_t _M_length;
        size_t _M_capacity;
        int _M_refcount;
        static size_t _S_empty_rep_storage[];
        static const C _S_terminal;
        void _M_destroy(const A &) throw();

        C *data() { return reinterpret_cast<C *>(this + 1); }
        static _Rep *empty() { return reinterpret_cast<_Rep *>(_S_empty_rep_storage); }
        static size_t max_size() { return (((size_t)-1 - sizeof(_Rep)) / sizeof(C) - 1) / 4; }
        static _Rep *create(size_t cap, size_t old_cap) {
            if (cap > max_size()) __throw_length_error("basic_string::_S_create");
            if (cap > old_cap && cap < 2 * old_cap) cap = 2 * old_cap;  // amortised growth
            _Rep *r = static_cast<_Rep *>(::operator new(sizeof(_Rep) + (cap + 1) * sizeof(C)));
            r->_M_capacity = cap;
            r->_M_refcount = 0;
            return r;
        }
        void set_length(size_t n) {  // also makes the rep sharable again
            if (this == empty()) return;
            _M_refcount = 0;
            _M_length = n;
            data()[n] = C();
        }
        void dispose() {
            if (this != empty() && __atomic_fetch_add(&_M_refcount, -1, __ATOMIC_ACQ_REL) <= 0) _M_destroy(A());
        }
        C *refcopy() {
            if (this != empty()) __atomic_fetch_add(&_M_refcount, 1, __ATOMIC_ACQ_REL);
            return data();
        }
        C *clone(size_t extra) {
            _Rep *r = create(_M_length + extra, _M_capacity);
            ch_copy(r->data(), data(), _M_length);
            r->set_length(_M_length);
            return r->data();
        }
        C *grab() { return _M_refcount >= 0 ? refcopy() : clone(0); }
    };

    basic_string() : _M_p(_Rep::empty()->data()) {}
    basic_string(const C *s, const A &a = A());
    basic_string(const C *s, size_t n, const A &a = A());
    basic_string(const basic_string &);
    ~basic_string();

    basic_string &append(const C *s, size_t n);
    basic_string &append(const basic_string &);
    basic_string &append(size_t n, C c);
    basic_string &assign(const C *s, size_t n);
    basic_string &assign(const basic_string &);
    basic_string &operator=(const basic_string &s) { return assign(s); }
    basic_string &replace(size_t pos, size_t n1, const C *s, size_t n2);
    void reserve(size_t n = 0);
    void push_back(C c);
    void swap(basic_string &s);
    size_t find_first_not_of(const C *s, size_t pos, size_t n) const;
    void _M_leak_hard();
    void _M_mutate(size_t pos, size_t len1, size_t len2);

    _Rep *rep() const { return reinterpret_cast<_Rep *>(_M_p) - 1; }
    const C *data() const { return _M_p; }
    size_t size() const { return rep()->_M_length; }
    size_t capacity() const { return rep()->_M_capacity; }
    bool shared() const { return rep()->_M_refcount > 0; }
    bool disjunct(const C *s) const { return s < _M_p || _M_p + size() < s; }

    C *_M_p;
};

template <typename C, typename Tr, typename A> size_t basic_string<C, Tr, A>::_Rep::_S_empty_rep_storage[4];
template <typename C, typename Tr, typename A> const C basic_string<C, Tr, A>::_Rep::_S_terminal = C();

template <typename C, typename Tr, typename A>
void basic_string<C, Tr, A>::_Rep::_M_destroy(const A &) throw() { ::operator delete(this); }

template <typename C, typename Tr, typename A>
basic_string<C, Tr, A>::basic_string(const C *s, size_t n, const A &) : _M_p(_Rep::empty()->data()) {
    if (!n) return;
    if (!s) rs_gnu_throw_logic_error("basic_string::_S_construct NULL not valid");
    _Rep *r = _Rep::create(n, 0);
    ch_copy(r->data(), s, n);
    r->set_length(n);
    _M_p = r->data();
}
template <typename C, typename Tr, typename A>
basic_string<C, Tr, A>::basic_string(const C *s, const A &a) : _M_p(_Rep::empty()->data()) {
    if (!s) rs_gnu_throw_logic_error("basic_string::_S_construct NULL not valid");
    basic_string t(s, ch_len(s), a);
    swap(t);
}
template <typename C, typename Tr, typename A>
basic_string<C, Tr, A>::basic_string(const basic_string &s) : _M_p(s.rep()->grab()) {}
template <typename C, typename Tr, typename A> basic_string<C, Tr, A>::~basic_string() { rep()->dispose(); }

// Replaces [pos, pos+len1) with len2 uninitialised characters, unsharing (or growing) as needed.
template <typename C, typename Tr, typename A>
void basic_string<C, Tr, A>::_M_mutate(size_t pos, size_t len1, size_t len2) {
    const size_t old = size(), new_size = old + len2 - len1, tail = old - pos - len1;
    if (new_size > capacity() || shared()) {
        _Rep *r = _Rep::create(new_size, capacity());
        ch_copy(r->data(), _M_p, pos);
        ch_copy(r->data() + pos + len2, _M_p + pos + len1, tail);
        rep()->dispose();
        _M_p = r->data();
    } else if (tail && len1 != len2) {
        ch_move(_M_p + pos + len2, _M_p + pos + len1, tail);
    }
    rep()->set_length(new_size);
}

template <typename C, typename Tr, typename A> void basic_string<C, Tr, A>::reserve(size_t res) {
    if (res == capacity() && !shared()) return;
    if (res < size()) res = size();
    C *p = rep()->clone(res - size());
    rep()->dispose();
    _M_p = p;
}

template <typename C, typename Tr, typename A> void basic_string<C, Tr, A>::_M_leak_hard() {
    if (rep() == _Rep::empty()) return;
    if (shared()) _M_mutate(0, 0, 0);
    rep()->_M_refcount = -1;
}

template <typename C, typename Tr, typename A>
basic_string<C, Tr, A> &basic_string<C, Tr, A>::append(const C *s, size_t n) {
    if (!n) return *this;
    if (n > _Rep::max_size() - size()) __throw_length_error("basic_string::append");
    const size_t len = size() + n;
    if (len > capacity() || shared()) {
        if (disjunct(s)) {
            reserve(len);
        } else {  // s points into this string: keep its offset across the reallocation
            const size_t off = s - _M_p;
            reserve(len);
            s = _M_p + off;
        }
    }
    ch_copy(_M_p + size(), s, n);
    rep()->set_length(len);
    return *this;
}
template <typename C, typename Tr, typename A>
basic_string<C, Tr, A> &basic_string<C, Tr, A>::append(const basic_string &str) {
    const size_t n = str.size();
    if (!n) return *this;
    const size_t len = size() + n;
    if (len > capacity() || shared()) reserve(len);
    ch_copy(_M_p + size(), str._M_p, n);
    rep()->set_length(len);
    return *this;
}
template <typename C, typename Tr, typename A>
basic_string<C, Tr, A> &basic_string<C, Tr, A>::append(size_t n, C c) {
    if (!n) return *this;
    if (n > _Rep::max_size() - size()) __throw_length_error("basic_string::append");
    const size_t len = size() + n;
    if (len > capacity() || shared()) reserve(len);
    ch_fill(_M_p + size(), n, c);
    rep()->set_length(len);
    return *this;
}
template <typename C, typename Tr, typename A>
basic_string<C, Tr, A> &basic_string<C, Tr, A>::assign(const basic_string &str) {
    if (rep() != str.rep()) {
        C *p = str.rep()->grab();
        rep()->dispose();
        _M_p = p;
    }
    return *this;
}
template <typename C, typename Tr, typename A>
basic_string<C, Tr, A> &basic_string<C, Tr, A>::assign(const C *s, size_t n) {
    if (n > _Rep::max_size()) __throw_length_error("basic_string::assign");
    if (disjunct(s) || shared()) {
        _M_mutate(0, size(), n);
        ch_copy(_M_p, s, n);
    } else {  // s is inside this unshared string
        ch_move(_M_p, s, n);
        rep()->set_length(n);
    }
    return *this;
}
template <typename C, typename Tr, typename A>
basic_string<C, Tr, A> &basic_string<C, Tr, A>::replace(size_t pos, size_t n1, const C *s, size_t n2) {
    if (pos > size()) rs_gnu_throw_out_of_range("basic_string::replace");
    if (n1 > size() - pos) n1 = size() - pos;
    if (n2 > _Rep::max_size() - (size() - n1)) __throw_length_error("basic_string::replace");
    if (disjunct(s) || shared()) {
        _M_mutate(pos, n1, n2);
        ch_copy(_M_p + pos, s, n2);
    } else {  // aliased source goes through a copy, no in-place juggling
        basic_string tmp(s, n2);
        _M_mutate(pos, n1, n2);
        ch_copy(_M_p + pos, tmp._M_p, n2);
    }
    return *this;
}
template <typename C, typename Tr, typename A> void basic_string<C, Tr, A>::push_back(C c) {
    const size_t len = size() + 1;
    if (len > capacity() || shared()) reserve(len);
    _M_p[size()] = c;
    rep()->set_length(len);
}
template <typename C, typename Tr, typename A> void basic_string<C, Tr, A>::swap(basic_string &s) {
    if (rep()->_M_refcount < 0) rep()->_M_refcount = 0;
    if (s.rep()->_M_refcount < 0) s.rep()->_M_refcount = 0;
    C *t = _M_p;
    _M_p = s._M_p;
    s._M_p = t;
}
template <typename C, typename Tr, typename A>
size_t basic_string<C, Tr, A>::find_first_not_of(const C *s, size_t pos, size_t n) const {
    for (; pos < size(); pos++) {
        size_t k = 0;
        while (k < n && s[k] != _M_p[pos]) k++;
        if (k == n) return pos;
    }
    return npos;
}

template class basic_string<char>;
template class basic_string<wchar_t>;
typedef basic_string<char> string;

// --- _Rb_tree base (std::map / std::set) ----------------------------------------------------------
// The header node: _M_parent = root, _M_left = leftmost, _M_right = rightmost, colour red; the root's
// parent is the header. Children are null at the leaves.
enum _Rb_tree_color { _S_red = false, _S_black = true };
struct _Rb_tree_node_base {
    _Rb_tree_color _M_color;
    _Rb_tree_node_base *_M_parent;
    _Rb_tree_node_base *_M_left;
    _Rb_tree_node_base *_M_right;
};
typedef _Rb_tree_node_base RbN;

_Rb_tree_node_base *_Rb_tree_increment(_Rb_tree_node_base *x) throw() {
    if (x->_M_right) {
        x = x->_M_right;
        while (x->_M_left) x = x->_M_left;
        return x;
    }
    RbN *y = x->_M_parent;
    while (x == y->_M_right) {
        x = y;
        y = y->_M_parent;
    }
    if (x->_M_right != y) x = y;  // not the root-is-rightmost case: y is the successor (or the header)
    return x;
}
const _Rb_tree_node_base *_Rb_tree_increment(const _Rb_tree_node_base *x) throw() {
    return _Rb_tree_increment(const_cast<RbN *>(x));
}
_Rb_tree_node_base *_Rb_tree_decrement(_Rb_tree_node_base *x) throw() {
    if (x->_M_color == _S_red && x->_M_parent->_M_parent == x) return x->_M_right;  // end() -> rightmost
    if (x->_M_left) {
        RbN *y = x->_M_left;
        while (y->_M_right) y = y->_M_right;
        return y;
    }
    RbN *y = x->_M_parent;
    while (x == y->_M_left) {
        x = y;
        y = y->_M_parent;
    }
    return y;
}

static void rb_rotate_left(RbN *x, RbN *&root) {
    RbN *y = x->_M_right;
    x->_M_right = y->_M_left;
    if (y->_M_left) y->_M_left->_M_parent = x;
    y->_M_parent = x->_M_parent;
    if (x == root) root = y;
    else if (x == x->_M_parent->_M_left) x->_M_parent->_M_left = y;
    else x->_M_parent->_M_right = y;
    y->_M_left = x;
    x->_M_parent = y;
}
static void rb_rotate_right(RbN *x, RbN *&root) {
    RbN *y = x->_M_left;
    x->_M_left = y->_M_right;
    if (y->_M_right) y->_M_right->_M_parent = x;
    y->_M_parent = x->_M_parent;
    if (x == root) root = y;
    else if (x == x->_M_parent->_M_right) x->_M_parent->_M_right = y;
    else x->_M_parent->_M_left = y;
    y->_M_right = x;
    x->_M_parent = y;
}

void _Rb_tree_insert_and_rebalance(const bool insert_left, RbN *x, RbN *p, RbN &header) throw() {
    RbN *&root = header._M_parent;
    x->_M_parent = p;
    x->_M_left = x->_M_right = 0;
    x->_M_color = _S_red;
    if (insert_left) {
        p->_M_left = x;  // also the leftmost when p is the header (empty tree)
        if (p == &header) {
            header._M_parent = x;
            header._M_right = x;
        } else if (p == header._M_left) {
            header._M_left = x;
        }
    } else {
        p->_M_right = x;
        if (p == header._M_right) header._M_right = x;
    }
    while (x != root && x->_M_parent->_M_color == _S_red) {  // CLRS insert fix-up
        RbN *g = x->_M_parent->_M_parent;
        if (x->_M_parent == g->_M_left) {
            RbN *u = g->_M_right;
            if (u && u->_M_color == _S_red) {
                x->_M_parent->_M_color = _S_black;
                u->_M_color = _S_black;
                g->_M_color = _S_red;
                x = g;
            } else {
                if (x == x->_M_parent->_M_right) {
                    x = x->_M_parent;
                    rb_rotate_left(x, root);
                }
                x->_M_parent->_M_color = _S_black;
                g->_M_color = _S_red;
                rb_rotate_right(g, root);
            }
        } else {
            RbN *u = g->_M_left;
            if (u && u->_M_color == _S_red) {
                x->_M_parent->_M_color = _S_black;
                u->_M_color = _S_black;
                g->_M_color = _S_red;
                x = g;
            } else {
                if (x == x->_M_parent->_M_left) {
                    x = x->_M_parent;
                    rb_rotate_right(x, root);
                }
                x->_M_parent->_M_color = _S_black;
                g->_M_color = _S_red;
                rb_rotate_left(g, root);
            }
        }
    }
    root->_M_color = _S_black;
}

// Unlinks z (whose memory the caller frees) and returns it.
RbN *_Rb_tree_rebalance_for_erase(RbN *z, RbN &header) throw() {
    RbN *&root = header._M_parent, *&leftmost = header._M_left, *&rightmost = header._M_right;
    RbN *y = z, *x, *xp;
    if (!y->_M_left) x = y->_M_right;
    else if (!y->_M_right) x = y->_M_left;
    else {  // two children: y = successor, moved into z's place (nodes are relinked, never copied)
        y = y->_M_right;
        while (y->_M_left) y = y->_M_left;
        x = y->_M_right;
    }
    if (y != z) {
        z->_M_left->_M_parent = y;
        y->_M_left = z->_M_left;
        if (y != z->_M_right) {
            xp = y->_M_parent;
            if (x) x->_M_parent = xp;
            xp->_M_left = x;
            y->_M_right = z->_M_right;
            z->_M_right->_M_parent = y;
        } else {
            xp = y;
        }
        if (root == z) root = y;
        else if (z->_M_parent->_M_left == z) z->_M_parent->_M_left = y;
        else z->_M_parent->_M_right = y;
        y->_M_parent = z->_M_parent;
        _Rb_tree_color c = y->_M_color;
        y->_M_color = z->_M_color;
        z->_M_color = c;
        y = z;  // the colour that left the tree is now z's
    } else {
        xp = y->_M_parent;
        if (x) x->_M_parent = xp;
        if (root == z) root = x;
        else if (z->_M_parent->_M_left == z) z->_M_parent->_M_left = x;
        else z->_M_parent->_M_right = x;
        if (leftmost == z) {
            if (!z->_M_right) leftmost = z->_M_parent;  // the header when the tree becomes empty
            else { leftmost = x; while (leftmost->_M_left) leftmost = leftmost->_M_left; }
        }
        if (rightmost == z) {
            if (!z->_M_left) rightmost = z->_M_parent;
            else { rightmost = x; while (rightmost->_M_right) rightmost = rightmost->_M_right; }
        }
    }
    if (y->_M_color != _S_red) {  // CLRS delete fix-up, with null leaves and an explicit parent
        while (x != root && (!x || x->_M_color == _S_black)) {
            if (x == xp->_M_left) {
                RbN *w = xp->_M_right;
                if (w->_M_color == _S_red) {
                    w->_M_color = _S_black;
                    xp->_M_color = _S_red;
                    rb_rotate_left(xp, root);
                    w = xp->_M_right;
                }
                if ((!w->_M_left || w->_M_left->_M_color == _S_black) &&
                    (!w->_M_right || w->_M_right->_M_color == _S_black)) {
                    w->_M_color = _S_red;
                    x = xp;
                    xp = xp->_M_parent;
                } else {
                    if (!w->_M_right || w->_M_right->_M_color == _S_black) {
                        w->_M_left->_M_color = _S_black;
                        w->_M_color = _S_red;
                        rb_rotate_right(w, root);
                        w = xp->_M_right;
                    }
                    w->_M_color = xp->_M_color;
                    xp->_M_color = _S_black;
                    if (w->_M_right) w->_M_right->_M_color = _S_black;
                    rb_rotate_left(xp, root);
                    break;
                }
            } else {
                RbN *w = xp->_M_left;
                if (w->_M_color == _S_red) {
                    w->_M_color = _S_black;
                    xp->_M_color = _S_red;
                    rb_rotate_right(xp, root);
                    w = xp->_M_left;
                }
                if ((!w->_M_right || w->_M_right->_M_color == _S_black) &&
                    (!w->_M_left || w->_M_left->_M_color == _S_black)) {
                    w->_M_color = _S_red;
                    x = xp;
                    xp = xp->_M_parent;
                } else {
                    if (!w->_M_left || w->_M_left->_M_color == _S_black) {
                        w->_M_right->_M_color = _S_black;
                        w->_M_color = _S_red;
                        rb_rotate_left(w, root);
                        w = xp->_M_left;
                    }
                    w->_M_color = xp->_M_color;
                    xp->_M_color = _S_black;
                    if (w->_M_left) w->_M_left->_M_color = _S_black;
                    rb_rotate_right(xp, root);
                    break;
                }
            }
        }
        if (x) x->_M_color = _S_black;
    }
    return y;
}

// --- _List_node_base (std::list) ------------------------------------------------------------------
struct _List_node_base {
    _List_node_base *_M_next;
    _List_node_base *_M_prev;
    static void swap(_List_node_base &x, _List_node_base &y) throw();
    void transfer(_List_node_base *first, _List_node_base *last) throw();
    void hook(_List_node_base *position) throw();
    void unhook() throw();
};
static void list_relink(_List_node_base &h) { h._M_next->_M_prev = h._M_prev->_M_next = &h; }
void _List_node_base::swap(_List_node_base &x, _List_node_base &y) throw() {
    const bool xe = x._M_next == &x, ye = y._M_next == &y;
    if (xe && ye) return;
    _List_node_base t = x;
    x = y;
    y = t;
    if (ye) x._M_next = x._M_prev = &x; else list_relink(x);
    if (xe) y._M_next = y._M_prev = &y; else list_relink(y);
}
void _List_node_base::transfer(_List_node_base *first, _List_node_base *last) throw() {  // [first, last) before this
    if (this == last) return;
    last->_M_prev->_M_next = this;
    first->_M_prev->_M_next = last;
    _M_prev->_M_next = first;
    _List_node_base *p = _M_prev;
    _M_prev = last->_M_prev;
    last->_M_prev = first->_M_prev;
    first->_M_prev = p;
}
void _List_node_base::hook(_List_node_base *pos) throw() {
    _M_next = pos;
    _M_prev = pos->_M_prev;
    pos->_M_prev->_M_next = this;
    pos->_M_prev = this;
}
void _List_node_base::unhook() throw() {
    _M_prev->_M_next = _M_next;
    _M_next->_M_prev = _M_prev;
}

// --- iostreams (char, "C" locale only) ------------------------------------------------------------
enum _Ios_Fmtflags { _S_boolalpha = 1, _S_dec = 2, _S_fixed = 4, _S_hex = 8, _S_internal = 16, _S_left = 32,
                     _S_oct = 64, _S_right = 128, _S_scientific = 256, _S_showbase = 512, _S_showpoint = 1024,
                     _S_showpos = 2048, _S_skipws = 4096, _S_unitbuf = 8192, _S_uppercase = 16384,
                     _S_adjustfield = 176, _S_basefield = 74, _S_floatfield = 260, _S_ios_fmtflags_end = 1 << 16 };
enum _Ios_Openmode { _S_app = 1, _S_ate = 2, _S_bin = 4, _S_in = 8, _S_out = 16, _S_trunc = 32,
                     _S_ios_openmode_end = 1 << 16 };
enum _Ios_Iostate { _S_goodbit = 0, _S_badbit = 1, _S_eofbit = 2, _S_failbit = 4, _S_ios_iostate_end = 1 << 16 };
enum _Ios_Seekdir { _S_beg = 0, _S_cur = 1, _S_end = 2, _S_ios_seekdir_end = 1 << 16 };

template <typename S> class fpos {
public:
    fpos(streamoff o = 0) : _M_off(o), _M_state() {}
    operator streamoff() const { return _M_off; }
    streamoff _M_off;
    S _M_state;
};
typedef fpos<__mbstate_t> streampos;

// The game imports only locale() and ~locale(): it never copies or queries one. The impl is a fixed
// non-null token ("C" locale), never dereferenced here.
class locale {
public:
    locale() throw();
    ~locale() throw();
    void *_M_impl;
};
static long g_classic_locale;
locale::locale() throw() : _M_impl(&g_classic_locale) {}
locale::~locale() throw() {}

class ios_base {
public:
    class Init {
    public:
        Init();
        ~Init();
    };
    class failure : public exception {
    public:
        explicit failure(const string &s) : _M_msg(s) {}
        virtual ~failure() throw() {}
        virtual const char *what() const throw() { return _M_msg.data(); }
        string _M_msg;
    };
    struct _Words {
        void *_M_pword;
        long _M_iword;
    };
    virtual ~ios_base();
    ios_base();

    streamsize _M_precision;
    streamsize _M_width;
    _Ios_Fmtflags _M_flags;
    _Ios_Iostate _M_exception;
    _Ios_Iostate _M_streambuf_state;
    void *_M_callbacks;
    _Words _M_word_zero;
    _Words _M_local_word[8];
    int _M_word_size;
    _Words *_M_word;
    locale _M_ios_locale;
};
static_assert(sizeof(ios_base) == 216, "ios_base");
static_assert(offsetof(ios_base, _M_precision) == 8 && offsetof(ios_base, _M_width) == 16 &&
              offsetof(ios_base, _M_flags) == 24 && offsetof(ios_base, _M_streambuf_state) == 32 &&
              offsetof(ios_base, _M_ios_locale) == 208, "ios_base fields");

// std::cout and friends aren't imported, so there is nothing to construct: a count is enough.
static int g_init_count;
ios_base::Init::Init() { __atomic_fetch_add(&g_init_count, 1, __ATOMIC_RELAXED); }
ios_base::Init::~Init() { __atomic_fetch_add(&g_init_count, -1, __ATOMIC_RELAXED); }

// Leaves the formatting fields to basic_ios::init (the game's inlined constructors call that next), but
// makes the object safe to destroy as it is.
ios_base::ios_base() : _M_callbacks(0), _M_word_zero(), _M_local_word(), _M_word_size(8), _M_word(_M_local_word) {}
ios_base::~ios_base() {
    if (_M_word != _M_local_word) delete[] _M_word;  // no iword/pword growth or callbacks here
}

template <typename C, typename Tr = char_traits<C> > class basic_ostream;

template <typename C, typename Tr = char_traits<C> > class basic_streambuf {
public:
    typedef int int_type;
    typedef streamoff off_type;
    typedef fpos<__mbstate_t> pos_type;
    static int_type eof() { return -1; }

    virtual ~basic_streambuf() {}
    basic_streambuf() : _M_in_beg(0), _M_in_cur(0), _M_in_end(0), _M_out_beg(0), _M_out_cur(0), _M_out_end(0) {}

    // The vtable order of GNU 4.2.1 (checked slot by slot against the system library: test/gnu_vtables.c).
    virtual void imbue(const locale &) {}
    virtual basic_streambuf *setbuf(C *, streamsize) { return this; }
    virtual pos_type seekoff(off_type, _Ios_Seekdir, _Ios_Openmode = _Ios_Openmode(_S_in | _S_out)) {
        return pos_type(off_type(-1));
    }
    virtual pos_type seekpos(pos_type, _Ios_Openmode = _Ios_Openmode(_S_in | _S_out)) {
        return pos_type(off_type(-1));
    }
    virtual int sync() { return 0; }
    virtual streamsize showmanyc() { return 0; }
    virtual streamsize xsgetn(C *s, streamsize n);
    virtual int_type underflow() { return eof(); }
    virtual int_type uflow();
    virtual int_type pbackfail(int_type = -1) { return eof(); }
    virtual streamsize xsputn(const C *s, streamsize n);
    virtual int_type overflow(int_type = -1) { return eof(); }

    // What GNU's inline members do, on the same six pointers the game's inlined code uses.
    int_type sgetc() { return _M_in_cur < _M_in_end ? (unsigned char)*_M_in_cur : underflow(); }
    int_type sbumpc() { return _M_in_cur < _M_in_end ? (unsigned char)*_M_in_cur++ : uflow(); }
    int_type snextc() { return sbumpc() == eof() ? eof() : sgetc(); }
    int_type sputc(C c) {
        if (_M_out_cur < _M_out_end) { *_M_out_cur++ = c; return (unsigned char)c; }
        return overflow((unsigned char)c);
    }
    streamsize sputn(const C *s, streamsize n) { return xsputn(s, n); }
    void setg(C *b, C *n, C *e) { _M_in_beg = b; _M_in_cur = n; _M_in_end = e; }
    void setp(C *b, C *e) { _M_out_beg = _M_out_cur = b; _M_out_end = e; }

    C *_M_in_beg, *_M_in_cur, *_M_in_end;
    C *_M_out_beg, *_M_out_cur, *_M_out_end;
    locale _M_buf_locale;
};
template <typename C, typename Tr> streamsize basic_streambuf<C, Tr>::xsgetn(C *s, streamsize n) {
    streamsize got = 0;
    while (got < n) {
        streamsize avail = _M_in_end - _M_in_cur;
        if (avail > 0) {
            if (avail > n - got) avail = n - got;
            memcpy(s + got, _M_in_cur, avail);
            _M_in_cur += avail;
            got += avail;
        } else {
            int_type c = uflow();
            if (c == eof()) break;
            s[got++] = (C)c;
        }
    }
    return got;
}
template <typename C, typename Tr> typename basic_streambuf<C, Tr>::int_type basic_streambuf<C, Tr>::uflow() {
    if (underflow() == eof()) return eof();
    return (unsigned char)*_M_in_cur++;
}
template <typename C, typename Tr> streamsize basic_streambuf<C, Tr>::xsputn(const C *s, streamsize n) {
    streamsize put = 0;
    while (put < n) {
        streamsize avail = _M_out_end - _M_out_cur;
        if (avail > 0) {
            if (avail > n - put) avail = n - put;
            memcpy(_M_out_cur, s + put, avail);
            _M_out_cur += avail;
            put += avail;
        } else {
            if (overflow((unsigned char)s[put]) == eof()) break;
            put++;
        }
    }
    return put;
}
static_assert(sizeof(basic_streambuf<char>) == 64, "streambuf");

template <typename C, typename Tr = char_traits<C>, typename A = allocator<C> >
class basic_stringbuf : public basic_streambuf<C, Tr> {
    typedef basic_streambuf<C, Tr> B;

public:
    typedef typename B::int_type int_type;
    typedef typename B::off_type off_type;
    typedef typename B::pos_type pos_type;

    explicit basic_stringbuf(_Ios_Openmode m = _Ios_Openmode(_S_in | _S_out)) : _M_mode() { init(m); }
    basic_stringbuf(const basic_string<C, Tr, A> &s, _Ios_Openmode m)
        : _M_mode(), _M_string(s.data(), s.size()) { init(m); }
    virtual ~basic_stringbuf() {}
    basic_string<C, Tr, A> str() const;

    virtual basic_streambuf<C, Tr> *setbuf(C *s, streamsize n);
    virtual pos_type seekoff(off_type off, _Ios_Seekdir way, _Ios_Openmode m = _Ios_Openmode(_S_in | _S_out));
    virtual pos_type seekpos(pos_type sp, _Ios_Openmode m = _Ios_Openmode(_S_in | _S_out));
    virtual streamsize showmanyc();
    virtual int_type underflow();
    virtual int_type pbackfail(int_type c = -1);
    virtual int_type overflow(int_type c = -1);

    void init(_Ios_Openmode m) {
        _M_mode = m;
        sync_areas(const_cast<C *>(_M_string.data()), 0, (m & (_S_ate | _S_app)) ? _M_string.size() : 0);
    }
    // The get area over the string, the put area over its whole capacity (writes go straight into the
    // string's buffer past its recorded length; str() reads up to the put pointer).
    void sync_areas(C *base, size_t i, size_t o) {
        C *endg = base + _M_string.size(), *endp = base + _M_string.capacity();
        if (base != _M_string.data()) {  // a buffer from setbuf()
            endg += i;
            i = 0;
            endp = endg;
        }
        if (_M_mode & _S_in) this->setg(base, base + i, endg);
        if (_M_mode & _S_out) {
            this->setp(base, endp);
            this->_M_out_cur += o;
            if (!(_M_mode & _S_in)) this->setg(endg, endg, endg);
        }
    }
    void update_egptr() {
        if (this->_M_out_cur && this->_M_out_cur > this->_M_in_end) {
            if (_M_mode & _S_in) this->setg(this->_M_in_beg, this->_M_in_cur, this->_M_out_cur);
            else this->setg(this->_M_out_cur, this->_M_out_cur, this->_M_out_cur);
        }
    }

    _Ios_Openmode _M_mode;
    basic_string<C, Tr, A> _M_string;
};
static_assert(sizeof(basic_stringbuf<char>) == 80, "stringbuf");

template <typename C, typename Tr, typename A> basic_string<C, Tr, A> basic_stringbuf<C, Tr, A>::str() const {
    if (this->_M_out_cur) {
        C *end = this->_M_out_cur > this->_M_in_end ? this->_M_out_cur : this->_M_in_end;
        return basic_string<C, Tr, A>(this->_M_out_beg, end - this->_M_out_beg);
    }
    return _M_string;
}
template <typename C, typename Tr, typename A>
basic_streambuf<C, Tr> *basic_stringbuf<C, Tr, A>::setbuf(C *s, streamsize n) {
    if (s && n >= 0) {
        _M_string._M_mutate(0, _M_string.size(), 0);
        sync_areas(s, n, 0);
    }
    return this;
}
template <typename C, typename Tr, typename A>
typename basic_stringbuf<C, Tr, A>::int_type basic_stringbuf<C, Tr, A>::underflow() {
    if (_M_mode & _S_in) {
        update_egptr();
        if (this->_M_in_cur < this->_M_in_end) return (unsigned char)*this->_M_in_cur;
    }
    return B::eof();
}
template <typename C, typename Tr, typename A> streamsize basic_stringbuf<C, Tr, A>::showmanyc() {
    if (!(_M_mode & _S_in)) return -1;
    update_egptr();
    return this->_M_in_end - this->_M_in_cur;
}
template <typename C, typename Tr, typename A>
typename basic_stringbuf<C, Tr, A>::int_type basic_stringbuf<C, Tr, A>::pbackfail(int_type c) {
    if (this->_M_in_beg >= this->_M_in_cur) return B::eof();
    if (c == B::eof()) {
        this->_M_in_cur--;
        return 0;
    }
    const bool same = this->_M_in_cur[-1] == (C)c;
    if (!same && !(_M_mode & _S_out)) return B::eof();
    this->_M_in_cur--;
    if (!same) *this->_M_in_cur = (C)c;
    return c;
}
template <typename C, typename Tr, typename A>
typename basic_stringbuf<C, Tr, A>::int_type basic_stringbuf<C, Tr, A>::overflow(int_type c) {
    if (!(_M_mode & _S_out)) return B::eof();
    if (c == B::eof()) return 0;
    if (this->_M_out_cur >= this->_M_out_end) {  // full: a string twice the size (at least 512), same contents
        const size_t used = this->_M_out_end - this->_M_out_beg, cap = _M_string.capacity();
        const size_t gpos = this->_M_in_cur - this->_M_in_beg;
        basic_string<C, Tr, A> tmp;
        tmp.reserve(2 * cap > 512 ? 2 * cap : 512);
        if (this->_M_out_beg) tmp.append(this->_M_out_beg, used);
        _M_string.swap(tmp);
        sync_areas(const_cast<C *>(_M_string.data()), gpos, used);
    }
    *this->_M_out_cur++ = (C)c;
    return c;
}
template <typename C, typename Tr, typename A>
typename basic_stringbuf<C, Tr, A>::pos_type basic_stringbuf<C, Tr, A>::seekoff(off_type off, _Ios_Seekdir way,
                                                                               _Ios_Openmode m) {
    pos_type ret(off_type(-1));
    bool in = (_S_in & m & _M_mode) != 0, out = (_S_out & m & _M_mode) != 0;
    const bool both = in && out && way != _S_cur;
    in &= !(m & _S_out);
    out &= !(m & _S_in);
    C *beg = in ? this->_M_in_beg : this->_M_out_beg;
    if ((beg || !off) && (in || out || both)) {
        update_egptr();
        off_type oi = off, oo = off;
        if (way == _S_cur) {
            oi += this->_M_in_cur - beg;
            oo += this->_M_out_cur - beg;
        } else if (way == _S_end) {
            oo = oi += this->_M_in_end - beg;
        }
        if ((in || both) && oi >= 0 && this->_M_in_end - beg >= oi) {
            this->_M_in_cur = beg + oi;
            ret = pos_type(oi);
        }
        if ((out || both) && oo >= 0 && this->_M_in_end - beg >= oo) {
            this->_M_out_cur = beg + oo;
            ret = pos_type(oo);
        }
    }
    return ret;
}
template <typename C, typename Tr, typename A>
typename basic_stringbuf<C, Tr, A>::pos_type basic_stringbuf<C, Tr, A>::seekpos(pos_type sp, _Ios_Openmode m) {
    pos_type ret(off_type(-1));
    const bool in = (_S_in & m & _M_mode) != 0, out = (_S_out & m & _M_mode) != 0;
    C *beg = in ? this->_M_in_beg : this->_M_out_beg;
    const off_type pos = sp;
    if ((beg || !pos) && (in || out)) {
        update_egptr();
        if (pos >= 0 && pos <= this->_M_in_end - beg) {
            if (in) this->_M_in_cur = this->_M_in_beg + pos;
            if (out) this->_M_out_cur = this->_M_out_beg + pos;
            ret = sp;
        }
    }
    return ret;
}

template <typename C, typename Tr = char_traits<C> > class basic_ios : public ios_base {
public:
    basic_ios() : _M_tie(0), _M_fill(), _M_fill_init(false), _M_streambuf(0), _M_ctype(0), _M_num_put(0),
                  _M_num_get(0) {}
    virtual ~basic_ios() {}
    void init(basic_streambuf<C, Tr> *sb);
    void clear(_Ios_Iostate state = _S_goodbit);
    C widen(char c) const;
    void setstate(int s) { clear(_Ios_Iostate(_M_streambuf_state | s)); }
    bool good() const { return _M_streambuf_state == 0; }
    C fill() {
        if (!_M_fill_init) { _M_fill = widen(' '); _M_fill_init = true; }
        return _M_fill;
    }

    basic_ostream<C, Tr> *_M_tie;
    C _M_fill;
    bool _M_fill_init;
    basic_streambuf<C, Tr> *_M_streambuf;
    // Facet caches: null. The game reaches number formatting, parsing and widen only through the
    // out-of-line members here (none of ctype's or num_put's own members is imported).
    const void *_M_ctype, *_M_num_put, *_M_num_get;
};
static_assert(sizeof(basic_ios<char>) == 264 && offsetof(basic_ios<char>, _M_streambuf) == 232, "basic_ios");

template <typename C, typename Tr> void basic_ios<C, Tr>::init(basic_streambuf<C, Tr> *sb) {
    _M_precision = 6;
    _M_width = 0;
    _M_flags = _Ios_Fmtflags(_S_skipws | _S_dec);
    _M_tie = 0;
    _M_fill = C();
    _M_fill_init = false;
    _M_exception = _S_goodbit;
    _M_streambuf = sb;
    _M_streambuf_state = sb ? _S_goodbit : _S_badbit;
}
template <typename C, typename Tr> void basic_ios<C, Tr>::clear(_Ios_Iostate state) {
    _M_streambuf_state = _M_streambuf ? state : _Ios_Iostate(state | _S_badbit);
    if (_M_exception & _M_streambuf_state) throw ios_base::failure(string("basic_ios::clear"));
}
template <typename C, typename Tr> C basic_ios<C, Tr>::widen(char c) const { return (C)c; }

template <typename C, typename Tr> class basic_ostream : virtual public basic_ios<C, Tr> {
public:
    basic_ostream() {}
    virtual ~basic_ostream() {}
    basic_ostream &put(C c);
    basic_ostream &write(const C *s, streamsize n);
    template <typename V> basic_ostream &_M_insert(V v);
    basic_ostream &flush() {
        if (this->_M_streambuf && this->_M_streambuf->sync() == -1) this->setstate(_S_badbit);
        return *this;
    }
    // The sentry: flush the tied stream, refuse a stream that isn't good; afterwards honour unitbuf.
    bool begin() {
        if (this->_M_tie && this->good()) this->_M_tie->flush();
        if (this->good()) return true;
        this->setstate(_S_failbit);
        return false;
    }
    // An exception from the stream buffer: badbit, and the exception goes on only when exceptions() has badbit
    // (4.2.1's _M_setstate). Called from a catch handler.
    void caught() {
        this->_M_streambuf_state = _Ios_Iostate(this->_M_streambuf_state | _S_badbit);
        if (this->_M_exception & _S_badbit) throw;
    }
    void end() {
        if ((this->_M_flags & _S_unitbuf) && this->_M_streambuf && this->_M_streambuf->sync() == -1)
            this->setstate(_S_badbit);
    }
    // Writes s padded to width() with fill(): after the first `split` characters for internal, before
    // them for right (the default), after them for left. Resets width() to 0, as every formatted output does.
    void padded(const C *s, streamsize n, streamsize split) {
        const streamsize w = this->_M_width;
        this->_M_width = 0;
        streamsize pad = w > n ? w - n : 0, before = 0, after = 0, at = 0;
        const int adj = this->_M_flags & _S_adjustfield;
        if (adj == _S_left) after = pad;
        else if (adj == _S_internal) before = pad, at = split;
        else before = pad;
        C f = pad ? this->fill() : C();
        bool ok = this->_M_streambuf->sputn(s, at) == at;
        for (streamsize i = 0; ok && i < before; i++) ok = this->_M_streambuf->sputc(f) != -1;
        ok = ok && this->_M_streambuf->sputn(s + at, n - at) == n - at;
        for (streamsize i = 0; ok && i < after; i++) ok = this->_M_streambuf->sputc(f) != -1;
        if (!ok) this->setstate(_S_badbit);
    }
};

template <typename C, typename Tr> basic_ostream<C, Tr> &basic_ostream<C, Tr>::put(C c) {
    if (begin()) {
        try {
            if (this->_M_streambuf->sputc(c) == -1) this->setstate(_S_badbit);
        } catch (...) {
            caught();
        }
        end();
    }
    return *this;
}
template <typename C, typename Tr> basic_ostream<C, Tr> &basic_ostream<C, Tr>::write(const C *s, streamsize n) {
    if (begin()) {
        try {
            if (this->_M_streambuf->sputn(s, n) != n) this->setstate(_S_badbit);
        } catch (...) {
            caught();
        }
        end();
    }
    return *this;
}

// Number formatting as the "C" locale's num_put does it, from the flags, precision and width fields.
static int fmt_int(char *buf, size_t n, unsigned long long v, bool neg, bool is_signed, int flags, int *split) {
    const int base = flags & _S_basefield;
    char spec[8], *p = spec;
    *p++ = '%';
    if (base == _S_oct || base == _S_hex) {
        if ((flags & _S_showbase) && v) *p++ = '#';
        *p++ = 'l';
        *p++ = 'l';
        *p++ = base == _S_oct ? 'o' : (flags & _S_uppercase) ? 'X' : 'x';
        *p = 0;
        int len = snprintf(buf, n, spec, v);
        *split = (base == _S_hex && (flags & _S_showbase) && v) ? 2 : 0;
        return len;
    }
    int len = snprintf(buf, n, "%s%llu", neg ? "-" : is_signed && (flags & _S_showpos) ? "+" : "", v);
    *split = buf[0] == '-' || buf[0] == '+';
    return len;
}
static int fmt_double(char *buf, size_t n, double v, int flags, long precision, int *split) {
    char spec[12], *p = spec;
    *p++ = '%';
    if (flags & _S_showpos) *p++ = '+';
    if (flags & _S_showpoint) *p++ = '#';
    *p++ = '.';
    *p++ = '*';
    const int ff = flags & _S_floatfield;
    const bool up = flags & _S_uppercase;
    *p++ = ff == _S_fixed ? 'f' : ff == _S_scientific ? (up ? 'E' : 'e') : (up ? 'G' : 'g');
    *p = 0;
    int len = snprintf(buf, n, spec, precision < 0 ? 6 : (int)precision, v);
    *split = buf[0] == '-' || buf[0] == '+';
    return len;
}

template <typename C, typename Tr> template <typename V> basic_ostream<C, Tr> &basic_ostream<C, Tr>::_M_insert(V v) {
    if (begin()) {
        char buf[400];  // %f of DBL_MAX is 309 digits + precision
        int split = 0, len;
        if (__is_floating_point(V)) {
            len = fmt_double(buf, sizeof buf, (double)v, this->_M_flags, this->_M_precision, &split);
        } else {
            const bool is_signed = (V)-1 < 0, neg = is_signed && v < 0;  // showpos: signed types only
            len = fmt_int(buf, sizeof buf, neg ? 0ULL - (unsigned long long)v : (unsigned long long)v, neg,
                          is_signed, this->_M_flags, &split);
        }
        if (len >= (int)sizeof buf) len = sizeof buf - 1;
        C wbuf[400];
        for (int i = 0; i < len; i++) wbuf[i] = this->widen(buf[i]);
        try {
            padded(wbuf, len, split);
        } catch (...) {
            caught();
        }
        end();
    }
    return *this;
}

template <typename C, typename Tr>
basic_ostream<C, Tr> &__ostream_insert(basic_ostream<C, Tr> &o, const C *s, streamsize n) {
    if (o.begin()) {
        try {
            o.padded(s, n, 0);  // strings have no sign to split at: internal acts as right
        } catch (...) {
            o.caught();
        }
        o.end();
    }
    return o;
}

template <typename C, typename Tr = char_traits<C> > class basic_istream : virtual public basic_ios<C, Tr> {
public:
    basic_istream() : _M_gcount(0) {}
    virtual ~basic_istream() {}
    template <typename V> basic_istream &_M_extract(V &v);
    streamsize _M_gcount;
};

// Unsigned integer extraction (the only kind imported) as the system library's "C" locale does it: the sentry
// skips white space (skipws), then an optional '+' (a '-' is no number: failbit, nothing read), a base from
// basefield (0: from a 0x / 0 prefix), digits. Overflow or no digits: failbit, the value unchanged. Reaching
// the end: eofbit.
template <typename C, typename Tr> template <typename V> basic_istream<C, Tr> &basic_istream<C, Tr>::_M_extract(V &v) {
    basic_streambuf<C, Tr> *sb = this->_M_streambuf;
    int err = 0;
    if (this->good()) {
        if (this->_M_tie) this->_M_tie->flush();
        if (this->_M_flags & _S_skipws) {
            int c = sb->sgetc();
            while (c != -1 && isspace(c)) c = sb->snextc();
            if (c == -1) err |= _S_eofbit;
        }
    }
    if (!this->good() || err) {
        this->setstate(err | _S_failbit);
        return *this;
    }
    int c = sb->sgetc();
    if (c == '+') c = sb->snextc();
    int bf = this->_M_flags & _S_basefield, base = bf == _S_oct ? 8 : bf == _S_hex ? 16 : bf == _S_dec ? 10 : 0;
    bool digits = false, overflow = false;
    if ((base == 0 || base == 16) && c == '0') {
        digits = true;  // a lone 0 is a number
        c = sb->snextc();
        if (c == 'x' || c == 'X') {
            base = 16;
            digits = false;
            c = sb->snextc();
        } else if (base == 0) {
            base = 8;
        }
    }
    if (base == 0) base = 10;
    unsigned long long r = 0;
    const unsigned long long max = (unsigned long long)(V)-1;
    for (; c != -1; c = sb->snextc()) {
        int d = isdigit(c) ? c - '0' : isxdigit(c) ? (tolower(c) - 'a' + 10) : 99;
        if (d >= base) break;
        digits = true;
        if (r > (max - d) / base) overflow = true;
        else r = r * base + d;
    }
    if (c == -1) err |= _S_eofbit;
    if (!digits || overflow) err |= _S_failbit;
    else v = (V)r;
    if (err) this->setstate(err);
    return *this;
}

template <typename C, typename Tr = char_traits<C> >
class basic_iostream : public basic_istream<C, Tr>, public basic_ostream<C, Tr> {
public:
    basic_iostream() {}
    virtual ~basic_iostream() {}
};

// The game constructs these inline (from the vtables and VTTs below); the constructors are here for
// tests and for completeness.
template <typename C, typename Tr = char_traits<C>, typename A = allocator<C> >
class basic_ostringstream : public basic_ostream<C, Tr> {
public:
    explicit basic_ostringstream(_Ios_Openmode m = _S_out) : _M_stringbuf(_Ios_Openmode(m | _S_out)) {
        this->init(&_M_stringbuf);
    }
    virtual ~basic_ostringstream() {}
    basic_stringbuf<C, Tr, A> _M_stringbuf;
};
template <typename C, typename Tr = char_traits<C>, typename A = allocator<C> >
class basic_istringstream : public basic_istream<C, Tr> {
public:
    explicit basic_istringstream(const basic_string<C, Tr, A> &s, _Ios_Openmode m = _S_in)
        : _M_stringbuf(s, _Ios_Openmode(m | _S_in)) {
        this->init(&_M_stringbuf);
    }
    virtual ~basic_istringstream() {}
    basic_stringbuf<C, Tr, A> _M_stringbuf;
};
template <typename C, typename Tr = char_traits<C>, typename A = allocator<C> >
class basic_stringstream : public basic_iostream<C, Tr> {
public:
    explicit basic_stringstream(_Ios_Openmode m = _Ios_Openmode(_S_out | _S_in)) : _M_stringbuf(m) {
        this->init(&_M_stringbuf);
    }
    virtual ~basic_stringstream() {}
    basic_stringbuf<C, Tr, A> _M_stringbuf;
};
static_assert(sizeof(basic_ostringstream<char>) == 352, "ostringstream");
static_assert(sizeof(basic_stringstream<char>) == 368, "stringstream");

template class basic_streambuf<char>;
template class basic_stringbuf<char>;
template class basic_ios<char>;
template class basic_ostream<char>;
template class basic_istream<char>;
template class basic_iostream<char>;
template class basic_ostringstream<char>;
template class basic_istringstream<char>;
template class basic_stringstream<char>;
template basic_ostream<char> &basic_ostream<char>::_M_insert(double);
template basic_ostream<char> &basic_ostream<char>::_M_insert(unsigned long);
template basic_istream<char> &basic_istream<char>::_M_extract(unsigned int &);
template basic_istream<char> &basic_istream<char>::_M_extract(unsigned short &);
template basic_istream<char> &basic_istream<char>::_M_extract(unsigned long long &);
template basic_ostream<char> &__ostream_insert(basic_ostream<char> &, const char *, streamsize);
}  // namespace std
