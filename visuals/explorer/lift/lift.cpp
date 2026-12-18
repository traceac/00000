#include "lift.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr size_t k_max_lift_insns = 200000;
constexpr size_t k_max_dump_strings = 20000;

enum : int {
	LOP_NOP = 0,
	LOP_BREAK = 1,
	LOP_LOADNIL = 2,
	LOP_LOADB = 3,
	LOP_LOADN = 4,
	LOP_LOADK = 5,
	LOP_MOVE = 6,
	LOP_GETGLOBAL = 7,
	LOP_SETGLOBAL = 8,
	LOP_GETUPVAL = 9,
	LOP_SETUPVAL = 10,
	LOP_CLOSEUPVALS = 11,
	LOP_GETIMPORT = 12,
	LOP_GETTABLE = 13,
	LOP_SETTABLE = 14,
	LOP_GETTABLEKS = 15,
	LOP_SETTABLEKS = 16,
	LOP_GETTABLEN = 17,
	LOP_SETTABLEN = 18,
	LOP_NEWCLOSURE = 19,
	LOP_NAMECALL = 20,
	LOP_CALL = 21,
	LOP_RETURN = 22,
	LOP_JUMP = 23,
	LOP_JUMPBACK = 24,
	LOP_JUMPIF = 25,
	LOP_JUMPIFNOT = 26,
	LOP_NEWTABLE = 53,
	LOP_DUPTABLE = 54,
	LOP_SETLIST = 55,
	LOP_FORGLOOP = 58,
	LOP_GETVARARGS = 63,
	LOP_DUPCLOSURE = 64,
	LOP_PREPVARARGS = 65,
	LOP_LOADKX = 66,
	LOP_CAPTURE = 70,
	LOP_GETUDATAKS = 83,
	LOP_NAMECALLUDATA = 85,
	LOP_CALLFB = 87,
};

struct Reader {
	const std::uint8_t* p{ nullptr };
	const std::uint8_t* end{ nullptr };

	size_t Left() const { return p && p <= end ? static_cast<size_t>(end - p) : 0; }
	bool Take(void* dst, size_t n)
	{
		if (Left() < n) return false;
		std::memcpy(dst, p, n);
		p += n;
		return true;
	}
	bool U8(std::uint8_t& v) { return Take(&v, 1); }
	bool U32(std::uint32_t& v) { return Take(&v, 4); }
	bool VarInt(std::uint32_t& v)
	{
		v = 0;
		std::uint32_t shift = 0;
		for (;;)
		{
			std::uint8_t b = 0;
			if (!U8(b)) return false;
			if (shift >= 32) return false;
			v |= static_cast<std::uint32_t>(b & 0x7f) << shift;
			if ((b & 0x80) == 0) return true;
			shift += 7;
		}
	}
	bool String(std::string& s)
	{
		std::uint32_t n = 0;
		if (!VarInt(n) || Left() < n) return false;
		s.assign(reinterpret_cast<const char*>(p), n);
		p += n;
		return true;
	}
	bool Skip(size_t n)
	{
		if (Left() < n) return false;
		p += n;
		return true;
	}
};

std::string EscapeLua(const std::string& s)
{
	std::string o;
	o.reserve(s.size() + 8);
	o.push_back('"');
	for (unsigned char c : s)
	{
		if (c == '\\' || c == '"') { o.push_back('\\'); o.push_back(static_cast<char>(c)); }
		else if (c == '\n') o += "\\n";
		else if (c == '\r') o += "\\r";
		else if (c == '\t') o += "\\t";
		else if (c < 32 || c >= 127)
		{
			char buf[8];
			std::snprintf(buf, sizeof(buf), "\\x%02X", c);
			o += buf;
		}
		else o.push_back(static_cast<char>(c));
	}
	o.push_back('"');
	return o;
}
bool IsLuauVersion(std::uint8_t v)
{
	return (v >= 3 && v <= 11) || v == 0;
}
bool LooksLikeLuau(const std::vector<std::uint8_t>& bc)
{
	return !bc.empty() && IsLuauVersion(bc[0]);
}

std::string HexHead(const std::vector<std::uint8_t>& b, size_t n = 16)
{
	std::string h;
	char buf[4];
	for (size_t i = 0; i < b.size() && i < n; ++i)
	{
		std::snprintf(buf, sizeof(buf), "%02X", b[i]);
		if (i) h.push_back(' ');
		h += buf;
	}
	return h;
}

struct ProtoView {
	struct Loc {
		std::uint32_t name_id = 0;
		std::uint32_t start = 0;
		std::uint32_t end = 0;
		std::uint8_t reg = 0;
		std::string name;
	};
	std::vector<std::uint32_t> code;
	std::vector<std::string> kstr; // constant table as printable (strings/numbers)
	std::vector<int> kkind; // 0=nil 1=bool 2=num 3=str 4=other 6=closure proto id
	std::vector<std::uint32_t> subs;
	std::vector<Loc> locals;
	std::vector<std::uint32_t> up_ids;
	std::vector<std::string> upnames;
	std::uint8_t maxstack = 0;
	std::uint8_t numparams = 0;
};

bool op_aux(int o)
{
	switch (o) {
	case LOP_GETGLOBAL: case LOP_SETGLOBAL: case LOP_GETIMPORT:
	case LOP_GETTABLEKS: case LOP_SETTABLEKS: case LOP_NAMECALL:
	case 27: case 28: case 29: case 30: case 31: case 32:
	case LOP_NEWTABLE: case LOP_SETLIST: case LOP_FORGLOOP:
	case 60: case LOP_LOADKX: case 74: case 75:
	case 77: case 78: case 79: case 80:
	case LOP_GETUDATAKS: case 84: case LOP_NAMECALLUDATA:
	case 86: case LOP_CALLFB: case 88: case 90: case 91: case 93: case 94:
		return true;
	default:
		return false;
	}
}

int DecodeOp(std::uint32_t insn, int key)
{
	const int wire = static_cast<int>(insn & 0xFF);
	if (key <= 1)
		return wire;
	return (wire * key) & 0xFF;
}

int score_key(const std::vector<std::uint32_t>& code, int key)
{
	int ok = 0;
	int bad = 0;
	for (size_t pc = 0; pc < code.size();) {
		const int op = DecodeOp(code[pc], key);
		if (op < 0 || op >= 95) {
			++bad;
			++pc;
			continue;
		}
		++ok;
		if (op_aux(op)) {
			if (pc + 1 >= code.size()) {
				++bad;
				break;
			}
			pc += 2;
		} else {
			++pc;
		}
	}
	return ok * 2 - bad * 5;
}

std::optional<int> RecoverEncodingKey(const std::vector<std::uint32_t>& code)
{
	if (code.empty())
		return std::nullopt;
	int best_k = 1;
	int best_s = score_key(code, 1);
	auto consider = [&](int k) {
		const int s = score_key(code, k);
		if (s > best_s) {
			best_s = s;
			best_k = k;
		}
	};
	consider(203);
	for (int k = 3; k < 256; k += 2)
		consider(k);
	return best_k;
}

bool SkipProtoBody(Reader& r, std::uint8_t version, ProtoView* capture)
{
	std::uint32_t proto_size = 0;
	if (version >= 12 && !r.VarInt(proto_size))
		return false;
	const std::uint8_t* proto_start = r.p;

	std::uint8_t maxstack = 0, numparams = 0, nup = 0, isva = 0;
	if (!r.U8(maxstack) || !r.U8(numparams) || !r.U8(nup) || !r.U8(isva))
		return false;

	std::uint8_t flags = 0;
	if (version >= 4)
	{
		if (!r.U8(flags)) return false;
		std::uint32_t typesize = 0;
		if (!r.VarInt(typesize) || !r.Skip(typesize)) return false;
	}

	std::uint32_t sizecode = 0;
	if (!r.VarInt(sizecode) || sizecode > 2'000'000 || r.Left() < static_cast<size_t>(sizecode) * 4) return false;
	std::vector<std::uint32_t> code;
	code.resize(sizecode);
	for (std::uint32_t i = 0; i < sizecode; ++i)
	{
		if (!r.U32(code[i])) return false;
	}

	std::uint32_t sizek = 0;
	if (!r.VarInt(sizek) || sizek > 500'000 || r.Left() < sizek) return false;

	std::vector<std::string> kstr;
	std::vector<int> kkind;
	kstr.resize(sizek);
	kkind.assign(sizek, 4);

	for (std::uint32_t i = 0; i < sizek; ++i)
	{
		std::uint8_t tag = 0;
		if (!r.U8(tag)) return false;
		switch (tag)
		{
		case 0: // nil
			kkind[i] = 0; kstr[i] = "nil";
			break;
		case 1: // bool
		{
			std::uint8_t b = 0;
			if (!r.U8(b)) return false;
			kkind[i] = 1; kstr[i] = b ? "true" : "false";
			break;
		}
		case 2: // number
		{
			double d = 0;
			if (!r.Take(&d, 8)) return false;
			kkind[i] = 2;
			char buf[64];
			std::snprintf(buf, sizeof(buf), "%.17g", d);
			kstr[i] = buf;
			break;
		}
		case 3: // string
		{
			std::uint32_t idx = 0;
			if (!r.VarInt(idx)) return false;
			kkind[i] = 3;
			kstr[i] = "\x01" + std::to_string(idx); // marker + 1-based string index
			break;
		}
		case 4: // import
		{
			std::uint32_t imp = 0;
			if (!r.U32(imp)) return false;
			kkind[i] = 4; kstr[i] = "import";
			break;
		}
		case 5: // table
		{
			std::uint32_t len = 0;
			if (!r.VarInt(len)) return false;
			for (std::uint32_t j = 0; j < len; ++j)
			{
				std::uint32_t dummy = 0;
				if (!r.VarInt(dummy)) return false;
			}
			kkind[i] = 4; kstr[i] = "{}";
			break;
		}
		case 6: // closure
		{
			std::uint32_t f = 0;
			if (!r.VarInt(f)) return false;
			kkind[i] = 6; kstr[i] = std::to_string(f);
			break;
		}
		case 7: // vector
		{
			if (!r.Skip(16)) return false;
			kkind[i] = 4; kstr[i] = "vector";
			break;
		}
		case 8: // table with constants
		{
			std::uint32_t len = 0;
			if (!r.VarInt(len)) return false;
			for (std::uint32_t j = 0; j < len; ++j)
			{
				std::uint32_t key = 0;
				std::int32_t val = 0;
				if (!r.VarInt(key) || !r.Take(&val, 4)) return false;
			}
			kkind[i] = 4; kstr[i] = "{}";
			break;
		}
		case 9: // integer
		{
			std::uint8_t neg = 0;
			if (!r.U8(neg)) return false;
			std::uint64_t mag = 0;
			std::uint32_t shift = 0;
			for (;;)
			{
				std::uint8_t b = 0;
				if (!r.U8(b)) return false;
				mag |= static_cast<std::uint64_t>(b & 0x7f) << shift;
				if ((b & 0x80) == 0) break;
				shift += 7;
				if (shift > 63) return false;
			}
			kkind[i] = 2;
			char buf[64];
			if (neg)
				std::snprintf(buf, sizeof(buf), "-%llu", (unsigned long long)mag);
			else
				std::snprintf(buf, sizeof(buf), "%llu", (unsigned long long)mag);
			kstr[i] = buf;
			break;
		}
		case 10: // class shape
		{
			std::uint32_t dummy = 0;
			if (!r.VarInt(dummy)) return false;
			std::uint8_t priv_fields = 0, priv_methods = 0;
			if (!r.U8(priv_fields) || !r.U8(priv_methods)) return false;
			std::uint32_t props = 0, methods = 0;
			if (!r.VarInt(props) || !r.VarInt(methods)) return false;
			const std::uint32_t members = methods + props;
			if (members < priv_methods) return false;
			const std::uint32_t named = members - priv_methods;
			const std::uint32_t pub_fields = props > priv_fields ? props - priv_fields : 0;
			std::uint32_t count = pub_fields;
			if (named > props) count += named - props;
			for (std::uint32_t j = 0; j < count; ++j)
				if (!r.VarInt(dummy)) return false;
			kkind[i] = 4; kstr[i] = "class";
			break;
		}
		case 11: // vectord
		{
			if (!r.Skip(32)) return false;
			kkind[i] = 4; kstr[i] = "vector";
			break;
		}
		default:
			return false;
		}
	}

	std::uint32_t sizep = 0;
	if (!r.VarInt(sizep)) return false;
	std::vector<std::uint32_t> subs;
	subs.reserve(sizep);
	for (std::uint32_t i = 0; i < sizep; ++i)
	{
		std::uint32_t child = 0;
		if (!r.VarInt(child)) return false;
		subs.push_back(child);
	}

	std::uint32_t linedefined = 0;
	std::uint32_t debugname = 0;
	if (!r.VarInt(linedefined) || !r.VarInt(debugname)) return false;

	std::uint8_t lineinfo = 0;
	if (!r.U8(lineinfo)) return false;
	if (lineinfo)
	{
		std::uint8_t linegap = 0;
		if (!r.U8(linegap)) return false;
		if (linegap >= 32 || sizecode == 0) return false;
		const size_t intervals = ((static_cast<size_t>(sizecode) - 1) >> linegap) + 1;
		if (!r.Skip(static_cast<size_t>(sizecode) + intervals * 4)) return false;
	}

	std::uint8_t debuginfo = 0;
	if (!r.U8(debuginfo)) return false;
	if (debuginfo)
	{
		std::uint32_t sizelocals = 0;
		if (!r.VarInt(sizelocals)) return false;
		for (std::uint32_t i = 0; i < sizelocals; ++i)
		{
			ProtoView::Loc loc;
			if (!r.VarInt(loc.name_id) || !r.VarInt(loc.start) || !r.VarInt(loc.end) || !r.U8(loc.reg)) return false;
			if (capture) capture->locals.push_back(loc);
		}
		std::uint32_t sizeup = 0;
		if (!r.VarInt(sizeup)) return false;
		for (std::uint32_t i = 0; i < sizeup; ++i)
		{
			std::uint32_t u = 0;
			if (!r.VarInt(u)) return false;
			if (capture) capture->up_ids.push_back(u);
		}
	}

	if (version >= 11)
	{
		std::uint32_t n = 0;
		if (!r.VarInt(n)) return false;
		for (std::uint32_t i = 0; i < n; ++i)
		{
			std::uint8_t t = 0;
			if (!r.U8(t)) return false;
			if (t == 0 || t == 1)
			{
				std::uint32_t extra = 0;
				if (!r.VarInt(extra)) return false;
			}
		}
	}

	if (version >= 12 && (flags & (1 << 3)) != 0)
	{
		std::uint32_t shift = 0;
		for (;;)
		{
			std::uint8_t b = 0;
			if (!r.U8(b)) return false;
			if ((b & 0x80) == 0) break;
			shift += 7;
			if (shift > 63) return false;
		}
	}

	if (version >= 12)
	{
		const std::uint8_t* end = proto_start + proto_size;
		if (end < r.p || end > r.end) return false;
		r.p = end;
	}

	if (capture)
	{
		capture->code = std::move(code);
		capture->kstr = std::move(kstr);
		capture->kkind = std::move(kkind);
		capture->subs = std::move(subs);
		capture->maxstack = maxstack;
		capture->numparams = numparams;
	}
	return true;
}

void ResolveStringConstants(ProtoView& proto, const std::vector<std::string>& strings)
{
	for (size_t i = 0; i < proto.kstr.size(); ++i)
	{
		if (proto.kkind[i] != 3) continue;
		if (proto.kstr[i].size() < 2 || proto.kstr[i][0] != '\x01') continue;
		const int idx = std::atoi(proto.kstr[i].c_str() + 1);
		if (idx >= 1 && idx <= static_cast<int>(strings.size()))
			proto.kstr[i] = EscapeLua(strings[static_cast<size_t>(idx - 1)]);
		else
			proto.kstr[i] = "\"?\"";
	}
	auto raw = [&](std::uint32_t id) -> std::string {
		if (id == 0 || id > strings.size()) return {};
		return strings[id - 1];
	};
	auto ident = [](const std::string& s) {
		if (s.empty()) return false;
		unsigned char c = (unsigned char)s[0];
		if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_')) return false;
		for (unsigned char ch : s) {
			if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_'))
				return false;
		}
		return true;
	};
	for (auto& loc : proto.locals) {
		std::string n = raw(loc.name_id);
		if (ident(n)) loc.name = std::move(n);
	}
	proto.upnames.clear();
	for (std::uint32_t id : proto.up_ids) {
		std::string n = raw(id);
		proto.upnames.push_back(ident(n) ? n : std::string());
	}
}

bool id_char(unsigned char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

bool is_ident(const std::string& s)
{
	if (s.empty() || (s[0] >= '0' && s[0] <= '9') || !id_char((unsigned char)s[0])) return false;
	for (unsigned char c : s)
		if (!id_char(c)) return false;
	return true;
}

bool is_vreg(const std::string& n)
{
	if (n.size() < 2 || n[0] != 'v') return false;
	for (size_t i = 1; i < n.size(); ++i)
		if (n[i] < '0' || n[i] > '9') return false;
	return true;
}

bool reserved_name(const std::string& s)
{
	const char* k[] = {
		"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while",
		"script", "game", "workspace", "pairs", "ipairs", "pcall", "wait", "math", "string", "table", "Enum", "Instance", "spawn", "delay", "tick", "time", "typeof", "print",
		nullptr
	};
	for (int i = 0; k[i]; ++i)
		if (s == k[i]) return true;
	return false;
}

std::string sanitize_name(std::string raw)
{
	std::string o;
	for (unsigned char c : raw)
		if (id_char(c)) o.push_back((char)c);
	if (o.empty()) return {};
	if (o[0] >= '0' && o[0] <= '9') o = "_" + o;
	if (reserved_name(o)) return {};
	return o;
}

int count_from(const std::string& s, const std::string& name, size_t from)
{
	bool q = false;
	int n = 0;
	for (size_t i = 0; i < from && i < s.size(); ++i) {
		if (s[i] == '\\' && q) { ++i; continue; }
		if (s[i] == '"') q = !q;
	}
	for (size_t i = from; i < s.size(); ++i) {
		if (s[i] == '\\' && q) { ++i; continue; }
		if (s[i] == '"') { q = !q; continue; }
		if (q) continue;
		if (i + name.size() > s.size() || s.compare(i, name.size(), name) != 0) continue;
		unsigned char b = i ? (unsigned char)s[i - 1] : 0;
		unsigned char a = i + name.size() < s.size() ? (unsigned char)s[i + name.size()] : 0;
		if (id_char(b) || id_char(a)) continue;
		++n;
		i += name.size() - 1;
	}
	return n;
}

int count_uses(const std::string& line, const std::string& name)
{
	const auto eq = line.find(" = ");
	const size_t limit = eq == std::string::npos ? line.size() : eq;
	int n = 0;
	bool q = false;
	for (size_t k = 0; k < limit; ++k) {
		if (line[k] == '\\' && q) { ++k; continue; }
		if (line[k] == '"') { q = !q; continue; }
		if (q) continue;
		if (k + name.size() > limit || line.compare(k, name.size(), name) != 0) continue;
		const unsigned char b = k ? (unsigned char)line[k - 1] : 0;
		const unsigned char a = k + name.size() < line.size() ? (unsigned char)line[k + name.size()] : 0;
		if (id_char(b) || id_char(a)) continue;
		if (a == '[' || a == '.' || a == ':' || a == '(') ++n;
		k += name.size() - 1;
	}
	if (eq != std::string::npos) n += count_from(line, name, eq + 3);
	return n;
}

bool parse_local(const std::string& s, std::string& name, std::string& rhs)
{
	if (s.compare(0, 6, "local ") != 0) return false;
	size_t i = 6;
	if (i >= s.size() || !id_char((unsigned char)s[i]) || (s[i] >= '0' && s[i] <= '9')) return false;
	size_t b = i;
	while (i < s.size() && id_char((unsigned char)s[i])) ++i;
	if (i + 3 > s.size() || s.compare(i, 3, " = ") != 0) return false;
	name = s.substr(b, i - b);
	rhs = s.substr(i + 3);
	return true;
}

bool writes_name(const std::string& s, const std::string& name)
{
	size_t i = 0;
	if (s.compare(0, 6, "local ") == 0) i = 6;
	const auto eq = s.find(" = ", i);
	if (eq != std::string::npos) {
		bool list = true;
		bool hit = false;
		size_t p = i;
		while (p < eq) {
			if (s[p] == ' ' || s[p] == ',') { ++p; continue; }
			if (!id_char((unsigned char)s[p])) { list = false; break; }
			size_t b = p;
			while (p < eq && id_char((unsigned char)s[p])) ++p;
			if (s.compare(b, p - b, name) == 0) hit = true;
		}
		if (list) return hit;
	}
	if (i + name.size() > s.size() || s.compare(i, name.size(), name) != 0) return false;
	size_t j = i + name.size();
	if (j < s.size() && id_char((unsigned char)s[j])) return false;
	while (j < s.size() && s[j] == ' ') ++j;
	return j < s.size() && s[j] == '=';
}

bool mutates(const std::string& line, const std::string& name)
{
	size_t i = 0;
	if (line.compare(0, 6, "local ") == 0) {
		const auto eq = line.find(" = ");
		if (eq == std::string::npos) return false;
		i = eq + 3;
	}
	if (i + name.size() > line.size() || line.compare(i, name.size(), name) != 0) return false;
	const size_t j = i + name.size();
	if (j >= line.size() || (line[j] != '[' && line[j] != '.')) return false;
	const auto eq = line.find(" = ", j);
	if (eq == std::string::npos) return false;
	if (line[j] == '.') return true;
	return eq > 0 && line[eq - 1] == ']';
}

std::string replace_one(std::string s, const std::string& name, const std::string& put, size_t from)
{
	bool q = false;
	for (size_t i = 0; i < from && i < s.size(); ++i) {
		if (s[i] == '\\' && q) { ++i; continue; }
		if (s[i] == '"') q = !q;
	}
	for (size_t i = from; i < s.size(); ++i) {
		if (s[i] == '\\' && q) { ++i; continue; }
		if (s[i] == '"') { q = !q; continue; }
		if (q) continue;
		if (i + name.size() > s.size() || s.compare(i, name.size(), name) != 0) continue;
		unsigned char b = i ? (unsigned char)s[i - 1] : 0;
		unsigned char a = i + name.size() < s.size() ? (unsigned char)s[i + name.size()] : 0;
		if (id_char(b) || id_char(a)) continue;
		s.replace(i, name.size(), put);
		return s;
	}
	return s;
}

bool bare_rhs(const std::string& rhs)
{
	if (rhs.size() >= 2 && rhs.front() == '"' && rhs.back() == '"') return true;
	if (rhs == "nil" || rhs == "true" || rhs == "false" || rhs == "{}") return true;
	if (is_ident(rhs)) return true;
	const char* ops[] = { " and ", " or ", " + ", " - ", " * ", " / ", " .. ", " ^ ", " % ", " // ", nullptr };
	for (int i = 0; ops[i]; ++i)
		if (rhs.find(ops[i]) != std::string::npos) return false;
	return true;
}

std::string method_name(const std::string& rhs)
{
	const char* keys[] = { ":WaitForChild(\"", ":FindFirstChild(\"", ":FindFirstChildOfClass(\"", ":GetService(\"", ":WaitForChildWhichIsA(\"", nullptr };
	size_t best = 0;
	bool any = false;
	std::string picked;
	for (int k = 0; keys[k]; ++k) {
		const std::string key = keys[k];
		const auto p = rhs.rfind(key);
		if (p == std::string::npos) continue;
		if (any && p < best) continue;
		const size_t q = p + key.size();
		const auto e = rhs.find('"', q);
		if (e == std::string::npos) continue;
		best = p;
		any = true;
		picked = rhs.substr(q, e - q);
	}
	if (any) return sanitize_name(picked);
	if (rhs.size() > 4 && rhs.back() == ']') {
		const auto b = rhs.rfind("[\"");
		if (b != std::string::npos) {
			const auto e = rhs.find('"', b + 2);
			if (e != std::string::npos && e + 2 == rhs.size() && rhs[e + 1] == ']')
				return sanitize_name(rhs.substr(b + 2, e - (b + 2)));
		}
	}
	return {};
}

std::string key_assigned(const std::string& line, const std::string& name)
{
	const std::string tail = "] = " + name;
	if (line.size() <= tail.size()) return {};
	if (line.compare(line.size() - tail.size(), tail.size(), tail) != 0) return {};
	const auto b = line.rfind("[\"", line.size() - tail.size());
	if (b == std::string::npos) return {};
	const auto e = line.find('"', b + 2);
	if (e == std::string::npos || e + 1 >= line.size() || line[e + 1] != ']') return {};
	return sanitize_name(line.substr(b + 2, e - (b + 2)));
}

std::string subst_all(std::string s, const std::vector<std::pair<std::string, std::string>>& map, size_t from)
{
	bool q = false;
	std::string out;
	size_t i = 0;
	for (; i < from && i < s.size(); ++i) {
		out.push_back(s[i]);
		if (s[i] == '\\' && q) { if (i + 1 < s.size()) out.push_back(s[++i]); continue; }
		if (s[i] == '"') q = !q;
	}
	for (; i < s.size(); ++i) {
		if (s[i] == '\\' && q) { out.push_back(s[i]); if (i + 1 < s.size()) out.push_back(s[++i]); continue; }
		if (s[i] == '"') { q = !q; out.push_back(s[i]); continue; }
		if (!q) {
			bool hit = false;
			for (const auto& it : map) {
				if (i + it.first.size() > s.size() || s.compare(i, it.first.size(), it.first) != 0) continue;
				unsigned char b = i ? (unsigned char)s[i - 1] : 0;
				unsigned char a = i + it.first.size() < s.size() ? (unsigned char)s[i + it.first.size()] : 0;
				if (id_char(b) || id_char(a)) continue;
				out += it.second;
				i += it.first.size() - 1;
				hit = true;
				break;
			}
			if (hit) continue;
		}
		out.push_back(s[i]);
	}
	return out;
}

std::string unique_name(const std::string& base, const std::set<std::string>& taken)
{
	if (!taken.count(base)) return base;
	for (int n = 2; n < 50; ++n) {
		std::string s = base + std::to_string(n);
		if (!taken.count(s)) return s;
	}
	return {};
}

std::string fold_locals(const std::string& text)
{
	std::vector<std::string> lines;
	for (size_t i = 0; i < text.size();) {
		size_t eol = text.find('\n', i);
		if (eol == std::string::npos) eol = text.size();
		std::string line = text.substr(i, eol - i);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		lines.push_back(std::move(line));
		i = eol < text.size() ? eol + 1 : text.size();
	}

	auto stitch = [&]() {
	for (size_t n = 0; n + 1 < lines.size(); ++n) {
		std::string name, rhs;
		if (!parse_local(lines[n], name, rhs)) {
			size_t i = 0;
			if (lines[n].empty() || !id_char((unsigned char)lines[n][0])) continue;
			while (i < lines[n].size() && id_char((unsigned char)lines[n][i])) ++i;
			if (i + 3 > lines[n].size() || lines[n].compare(i, 3, " = ") != 0) continue;
			name = lines[n].substr(0, i);
			rhs = lines[n].substr(i + 3);
			if (!is_vreg(name)) continue;
		}
		if (rhs.find('(') == std::string::npos || rhs.find("function") != std::string::npos) continue;
		size_t dst = n + 1;
		for (int hop = 0; hop < 3 && dst < lines.size(); ++hop, ++dst) {
			const std::string& nxt = lines[dst];
			const auto eq = nxt.find(" = ");
			if (eq != std::string::npos && nxt.size() >= 4 && nxt.compare(nxt.size() - 4, 4, "(...)") == 0) {
				bool on_lhs = false;
				for (size_t k = 0; k + name.size() <= eq; ++k) {
					if (nxt.compare(k, name.size(), name) != 0) continue;
					const unsigned char b = k ? (unsigned char)nxt[k - 1] : 0;
					const unsigned char a = k + name.size() < nxt.size() ? (unsigned char)nxt[k + name.size()] : 0;
					if (!id_char(b) && !id_char(a)) { on_lhs = true; break; }
				}
				if (!on_lhs) continue;
				bool between = false;
				for (size_t m = n + 1; m < dst && !between; ++m)
					if (count_uses(lines[m], name)) between = true;
				if (between) break;
				lines[dst].replace(lines[dst].size() - 4, 4, "(" + rhs + ")");
				lines[n].clear();
				break;
			}
			std::string skip_name, skip_rhs;
			if (parse_local(nxt, skip_name, skip_rhs) && skip_rhs.find('(') == std::string::npos) continue;
			std::string sr;
			size_t si = 0;
			if (!nxt.empty() && id_char((unsigned char)nxt[0])) {
				while (si < nxt.size() && id_char((unsigned char)nxt[si])) ++si;
				if (si + 3 <= nxt.size() && nxt.compare(si, 3, " = ") == 0) {
					sr = nxt.substr(si + 3);
					if (sr.find('(') == std::string::npos) continue;
				}
			}
			break;
		}
	}
	{
		std::vector<std::string> keep;
		for (auto& l : lines)
			if (!l.empty()) keep.push_back(std::move(l));
		lines.swap(keep);
	}
	};
	stitch();

	for (int pass = 0; pass < 12; ++pass) {
		bool changed = false;
		for (size_t i = 0; i < lines.size(); ++i) {
			std::string name, rhs;
			if (!parse_local(lines[i], name, rhs)) continue;
			if (!is_vreg(name)) continue;
			if (rhs.find("function") != std::string::npos || rhs.find("-- proto") != std::string::npos) continue;
			if (rhs.size() > 180) continue;
			int uses = 0;
			size_t where = 0;
			bool found = false;
			bool bad = false;
			for (size_t j = i + 1; j < lines.size(); ++j) {
				const bool wr = writes_name(lines[j], name);
				const int c = count_uses(lines[j], name);
				if (c && mutates(lines[j], name)) bad = true;
				uses += c;
				if (c && !found) { where = j; found = true; }
				if (wr) break;
			}
			if (bad || uses != 1 || !found) continue;
			if (where > i + 1) {
				bool clash = false;
				bool q = false;
				std::vector<std::string> deps;
				for (size_t k = 0; k < rhs.size(); ++k) {
					if (rhs[k] == '\\' && q) { ++k; continue; }
					if (rhs[k] == '"') { q = !q; continue; }
					if (q || !id_char((unsigned char)rhs[k]) || (rhs[k] >= '0' && rhs[k] <= '9')) continue;
					const size_t b = k;
					while (k < rhs.size() && id_char((unsigned char)rhs[k])) ++k;
					std::string tok = rhs.substr(b, k - b);
					if (k) --k;
					if (reserved_name(tok) || tok == name) continue;
					bool have = false;
					for (const auto& d : deps) if (d == tok) have = true;
					if (!have) deps.push_back(std::move(tok));
				}
				for (size_t j = i + 1; j < where && !clash; ++j)
					for (const auto& d : deps)
						if (writes_name(lines[j], d)) clash = true;
				if (clash) continue;
			}
			const std::string put = bare_rhs(rhs) ? rhs : ("(" + rhs + ")");
			const auto eq = lines[where].find(" = ");
			const size_t start = eq == std::string::npos ? 0 : eq + 3;
			const std::string next = replace_one(lines[where], name, put, start);
			if (next == lines[where]) continue;
			lines[where] = next;
			lines[i].clear();
			changed = true;
			break;
		}
		if (!changed) break;
		std::vector<std::string> keep;
		keep.reserve(lines.size());
		for (auto& l : lines)
			if (!l.empty()) keep.push_back(std::move(l));
		lines.swap(keep);
	}

	stitch();

	std::vector<std::string> hint(lines.size());
	for (size_t i = 0; i < lines.size(); ++i) {
		std::string name, rhs;
		if (!parse_local(lines[i], name, rhs) || !is_vreg(name) || rhs != "{}") continue;
		for (size_t j = i + 1; j < lines.size(); ++j) {
			if (writes_name(lines[j], name)) break;
			std::string key = key_assigned(lines[j], name);
			if (!key.empty()) { hint[i] = std::move(key); break; }
		}
	}

	std::vector<std::pair<std::string, std::string>> active;
	std::set<std::string> taken;
	std::set<std::string> seen;
	auto sorted = [&]() {
		auto m = active;
		std::sort(m.begin(), m.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
		return m;
	};
	auto drop_active = [&](const std::string& v) {
		for (size_t n = 0; n < active.size(); ++n) {
			if (active[n].first != v) continue;
			taken.erase(active[n].second);
			active.erase(active.begin() + n);
			break;
		}
	};

	for (size_t i = 0; i < lines.size(); ++i) {
		std::string name, rhs;
		if (!parse_local(lines[i], name, rhs)) {
			lines[i] = subst_all(lines[i], sorted(), 0);
			continue;
		}
		const auto map = sorted();
		std::string body = subst_all(rhs, map, 0);
		if (!is_vreg(name)) {
			if (seen.count(name))
				lines[i] = name + " = " + body;
			else {
				seen.insert(name);
				lines[i] = "local " + name + " = " + body;
			}
			continue;
		}
		drop_active(name);
		std::string pretty;
		if (body.find("function") == std::string::npos && body.find("-- proto") == std::string::npos) {
			pretty = method_name(body);
			if (pretty.empty() && i < hint.size()) pretty = hint[i];
			if (!pretty.empty()) pretty = unique_name(pretty, taken);
		}
		const std::string lhs = pretty.empty() ? name : pretty;
		if (!pretty.empty()) {
			active.push_back({ name, pretty });
			taken.insert(pretty);
		}
		const bool proto = body.find("-- proto") != std::string::npos;
		if (seen.count(lhs) && !proto)
			lines[i] = lhs + " = " + body;
		else {
			seen.insert(lhs);
			lines[i] = "local " + lhs + " = " + body;
		}
	}

	for (int pass = 0; pass < 40; ++pass) {
		bool changed = false;
		for (size_t i = 0; i + 1 < lines.size() && !changed; ++i) {
			std::string name, rhs;
			bool got = parse_local(lines[i], name, rhs);
			if (!got) {
				size_t k = 0;
				if (lines[i].empty() || !id_char((unsigned char)lines[i][0])) continue;
				while (k < lines[i].size() && id_char((unsigned char)lines[i][k])) ++k;
				if (k + 3 > lines[i].size() || lines[i].compare(k, 3, " = ") != 0) continue;
				name = lines[i].substr(0, k);
				rhs = lines[i].substr(k + 3);
				if (!is_vreg(name)) continue;
			}
			auto redef = [&](const std::string& line) {
				size_t at = 0;
				if (line.compare(0, 6, "local ") == 0) at = 6;
				if (at + name.size() > line.size() || line.compare(at, name.size(), name) != 0) return false;
				if (at && line.compare(0, 6, "local ") != 0) return false;
				const unsigned char c = at + name.size() < line.size() ? (unsigned char)line[at + name.size()] : 0;
				return c == ' ' || c == '=' || c == ',' || c == 0;
			};
			if (rhs == "{}" && is_vreg(name)) {
				for (size_t j = i + 1; j < lines.size(); ++j) {
					if (redef(lines[j])) break;
					const auto eq = lines[j].find(" = ");
					if (eq != std::string::npos && lines[j].substr(eq + 3) == name) {
						lines[j].replace(eq + 3, name.size(), "{}");
						lines[i].clear();
						changed = true;
						break;
					}
					if (count_uses(lines[j], name)) break;
				}
				continue;
			}
			if (!is_vreg(name) || rhs.find('(') == std::string::npos || rhs.find("function") != std::string::npos) continue;
			for (size_t j = i + 1; j < lines.size() && j <= i + 4; ++j) {
				const std::string& nxt = lines[j];
				if (nxt.size() >= 4 && nxt.compare(nxt.size() - 4, 4, "(...)") == 0) {
					const auto eq = nxt.find(" = ");
					if (eq == std::string::npos) break;
					bool on = false;
					for (size_t k = 0; k + name.size() <= eq; ++k) {
						if (nxt.compare(k, name.size(), name) != 0) continue;
						const unsigned char b = k ? (unsigned char)nxt[k - 1] : 0;
						const unsigned char a = k + name.size() < nxt.size() ? (unsigned char)nxt[k + name.size()] : 0;
						if (!id_char(b) && !id_char(a)) { on = true; break; }
					}
					if (!on) break;
					bool mid = false;
					for (size_t m = i + 1; m < j; ++m)
						if (count_uses(lines[m], name)) mid = true;
					if (mid) break;
					lines[j].replace(lines[j].size() - 4, 4, "(" + rhs + ")");
					lines[i].clear();
					changed = true;
					break;
				}
				std::string sn, sr;
				if (parse_local(nxt, sn, sr) && sr.find('(') == std::string::npos) continue;
				break;
			}
		}
		if (!changed) break;
		std::vector<std::string> keep;
		for (auto& l : lines)
			if (!l.empty()) keep.push_back(std::move(l));
		lines.swap(keep);
	}

	std::string out;
	for (const auto& l : lines) {
		out += l;
		out.push_back('\n');
	}
	return out;
}

std::string LiftProto(const ProtoView& proto, int enc_key, const std::vector<std::string>& /*strings*/)
{
	std::ostringstream ss;
	const auto& code = proto.code;
	if (code.size() > k_max_lift_insns)
		ss << "-- truncated: " << code.size() << " instructions, lifting first " << k_max_lift_insns << "\n";
	std::size_t at = 0;
	auto reg = [&](int r) {
		const ProtoView::Loc* best = nullptr;
		for (const auto& loc : proto.locals) {
			if ((int)loc.reg != r || loc.name.empty()) continue;
			if (at < loc.start || at >= loc.end) continue;
			if (!best || loc.start >= best->start) best = &loc;
		}
		if (best) return best->name;
		char b[16];
		std::snprintf(b, sizeof(b), "v%d", r);
		return std::string(b);
	};
	auto upn = [&](int u) {
		if (u >= 0 && u < (int)proto.upnames.size() && !proto.upnames[(size_t)u].empty())
			return proto.upnames[(size_t)u];
		char b[16];
		std::snprintf(b, sizeof(b), "up%d", u);
		return std::string(b);
	};

	const size_t last = std::min<size_t>(code.size(), k_max_lift_insns);
	for (size_t pc = 0; pc < last; ++pc)
	{
		at = pc;
		const std::uint32_t insn = code[pc];
		const int op = DecodeOp(insn, enc_key);
		const int A = static_cast<int>((insn >> 8) & 0xFF);
		const int B = static_cast<int>((insn >> 16) & 0xFF);
		const int C = static_cast<int>((insn >> 24) & 0xFF);
		const int D = static_cast<int>(static_cast<std::int16_t>(insn >> 16));

		auto kid_of = [&](std::uint32_t auxv) -> int {
			if (auxv < proto.kstr.size()) return (int)auxv;
			if ((auxv & 0xffffu) < proto.kstr.size()) return (int)(auxv & 0xffffu);
			return -1;
		};
		auto key_of = [&](std::uint32_t auxv) {
			const int kid = kid_of(auxv);
			if (kid < 0) return std::string("\"?\"");
			return proto.kstr[(size_t)kid];
		};
		auto bare = [](std::string s) {
			if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
			return s;
		};
		auto has_aux = [](int o) { return op_aux(o); };

		std::uint32_t aux = 0;
		if (has_aux(op) && pc + 1 < code.size())
		{
			aux = code[pc + 1];
			++pc;
		}

		switch (op)
		{
		case LOP_PREPVARARGS:
		case LOP_NOP:
		case LOP_BREAK:
		case LOP_CAPTURE:
			break;
		case LOP_LOADNIL:
			ss << "local " << reg(A) << " = nil\n";
			break;
		case LOP_LOADB:
			ss << "local " << reg(A) << " = " << (B ? "true" : "false") << "\n";
			break;
		case LOP_LOADN:
			ss << "local " << reg(A) << " = " << D << "\n";
			break;
		case LOP_LOADK:
			if (D >= 0 && D < static_cast<int>(proto.kstr.size()))
				ss << "local " << reg(A) << " = " << proto.kstr[static_cast<size_t>(D)] << "\n";
			else
				ss << "local " << reg(A) << " = nil -- bad K\n";
			break;
		case LOP_MOVE:
			ss << "local " << reg(A) << " = " << reg(B) << "\n";
			break;
		case LOP_GETIMPORT:
		{
			const int count = static_cast<int>(aux >> 30);
			const int id0 = static_cast<int>((aux >> 20) & 1023);
			const int id1 = static_cast<int>((aux >> 10) & 1023);
			const int id2 = static_cast<int>(aux & 1023);
			std::string path;
			auto append_k = [&](int id) {
				if (id < 0 || id >= static_cast<int>(proto.kstr.size())) return;
				std::string s = proto.kstr[static_cast<size_t>(id)];
				if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
					s = s.substr(1, s.size() - 2);
				if (!path.empty()) path.push_back('.');
				path += s;
			};
			if (count >= 1) append_k(id0);
			if (count >= 2) append_k(id1);
			if (count >= 3) append_k(id2);
			if (path.empty()) path = "?";
			ss << "local " << reg(A) << " = " << path << "\n";
			break;
		}
		case LOP_GETTABLEKS:
		case LOP_GETUDATAKS:
		{
			ss << "local " << reg(A) << " = " << reg(B) << "[" << key_of(aux) << "]\n";
			break;
		}
		case LOP_SETTABLEKS:
		{
			ss << reg(B) << "[" << key_of(aux) << "] = " << reg(A) << "\n";
			break;
		}
		case LOP_NAMECALL:
		case LOP_NAMECALLUDATA:
		{
			const std::string method = bare(key_of(aux));
			if (pc + 1 < code.size()) {
				const std::uint32_t call = code[pc + 1];
				const int cop = DecodeOp(call, enc_key);
				if ((cop == LOP_CALL || cop == LOP_CALLFB) && ((call >> 8) & 0xFF) == (unsigned)A) {
					const int cB = (int)((call >> 16) & 0xFF);
					const int cC = (int)((call >> 24) & 0xFF);
					const int nargs = cB == 0 ? -1 : cB - 1;
					const int nres = cC == 0 ? -1 : cC - 1;
					++pc;
					if (cop == LOP_CALLFB) ++pc;
					bool tail = false;
					if (nres < 0 && pc + 1 < code.size()) {
						const std::uint32_t nx = code[pc + 1];
						if (DecodeOp(nx, enc_key) == LOP_RETURN && ((nx >> 16) & 0xFF) == 0 && ((nx >> 8) & 0xFF) == (unsigned)A) {
							tail = true;
							++pc;
						}
					}
					if (tail) ss << "return ";
					else if (nres == 0) ss << "";
					else if (nres <= 1) ss << "local " << reg(A) << " = ";
					else {
						ss << "local ";
						for (int i = 0; i < nres; ++i) {
							if (i) ss << ", ";
							ss << reg(A + i);
						}
						ss << " = ";
					}
					ss << reg(B) << ":" << method << "(";
					if (nargs < 0) ss << "...";
					else {
						for (int i = 2; i <= nargs; ++i) {
							if (i > 2) ss << ", ";
							ss << reg(A + i);
						}
					}
					ss << ")\n";
					break;
				}
			}
			ss << "local " << reg(A) << " = " << reg(B) << ":" << method << "\n";
			break;
		}
		case LOP_GETTABLE:
			ss << "local " << reg(A) << " = " << reg(B) << "[" << reg(C) << "]\n";
			break;
		case LOP_SETTABLE:
			ss << reg(B) << "[" << reg(C) << "] = " << reg(A) << "\n";
			break;
		case LOP_GETTABLEN:
			ss << "local " << reg(A) << " = " << reg(B) << "[" << (C + 1) << "]\n";
			break;
		case LOP_SETTABLEN:
			ss << reg(B) << "[" << (C + 1) << "] = " << reg(A) << "\n";
			break;
		case LOP_GETUPVAL:
			ss << "local " << reg(A) << " = " << upn(B) << "\n";
			break;
		case LOP_SETUPVAL:
			ss << upn(B) << " = " << reg(A) << "\n";
			break;
		case LOP_NEWTABLE:
		case LOP_DUPTABLE:
			ss << "local " << reg(A) << " = {}\n";
			break;
		case LOP_NEWCLOSURE:
		{
			const unsigned slot = (unsigned)(insn >> 16);
			const unsigned id = slot < proto.subs.size() ? proto.subs[slot] : slot;
			ss << "local " << reg(A) << " = function() end -- proto " << id << "\n";
			break;
		}
		case LOP_DUPCLOSURE:
		{
			const unsigned slot = (unsigned)(insn >> 16);
			std::string id = "?";
			if (slot < proto.kkind.size() && proto.kkind[slot] == 6) id = proto.kstr[slot];
			ss << "local " << reg(A) << " = function() end -- proto " << id << "\n";
			break;
		}
		case LOP_LOADKX:
			ss << "local " << reg(A) << " = " << key_of(aux) << "\n";
			break;
		case LOP_GETGLOBAL:
			ss << "local " << reg(A) << " = " << bare(key_of(aux)) << "\n";
			break;
		case LOP_SETGLOBAL:
			ss << bare(key_of(aux)) << " = " << reg(A) << "\n";
			break;
		case LOP_CALL:
		case LOP_CALLFB:
		{
			const int nparams = B == 0 ? -1 : (B - 1);
			const int nres = C == 0 ? -1 : C - 1;
			bool tail = false;
			if (nres < 0 && pc + 1 < code.size()) {
				const std::uint32_t nx = code[pc + 1];
				if (DecodeOp(nx, enc_key) == LOP_RETURN && ((nx >> 16) & 0xFF) == 0 && ((nx >> 8) & 0xFF) == (unsigned)A) {
					tail = true;
					++pc;
				}
			}
			if (tail) ss << "return ";
			else if (nres == 0) ss << "";
			else if (nres <= 1) ss << "local " << reg(A) << " = ";
			else {
				ss << "local ";
				for (int i = 0; i < nres; ++i) {
					if (i) ss << ", ";
					ss << reg(A + i);
				}
				ss << " = ";
			}
			ss << reg(A) << "(";
			if (nparams < 0)
				ss << "...";
			else
			{
				for (int i = 1; i <= nparams; ++i)
				{
					if (i > 1) ss << ", ";
					ss << reg(A + i);
				}
			}
			ss << ")\n";
			break;
		}
		case LOP_RETURN:
		{
			ss << "return";
			const int n = B == 0 ? -1 : (B - 1);
			if (n < 0)
				ss << " ...";
			else if (n > 0)
			{
				ss << " ";
				for (int i = 0; i < n; ++i)
				{
					if (i) ss << ", ";
					ss << reg(A + i);
				}
			}
			ss << "\n";
			break;
		}
		case LOP_SETLIST:
		{
			const int n = C == 0 ? 0 : C - 1;
			const int index = (int)aux;
			for (int i = 0; i < n && i < 50; ++i)
				ss << reg(A) << "[" << (index + i) << "] = " << reg(A + 1 + i) << "\n";
			break;
		}
		case 45:
			ss << "local " << reg(A) << " = " << reg(B) << " and " << reg(C) << "\n";
			break;
		case 46:
			ss << "local " << reg(A) << " = " << reg(B) << " or " << reg(C) << "\n";
			break;
		case 47:
			ss << "local " << reg(A) << " = " << reg(B) << " and " << key_of((std::uint32_t)C) << "\n";
			break;
		case 48:
			ss << "local " << reg(A) << " = " << reg(B) << " or " << key_of((std::uint32_t)C) << "\n";
			break;
		case 49:
			ss << "local " << reg(A) << " = " << reg(B) << " .. " << reg(C) << "\n";
			break;
		case 50:
			ss << "local " << reg(A) << " = not " << reg(B) << "\n";
			break;
		case 51:
			ss << "local " << reg(A) << " = -" << reg(B) << "\n";
			break;
		case 52:
			ss << "local " << reg(A) << " = #" << reg(B) << "\n";
			break;
		case 33: case 34: case 35: case 36: case 37: case 38:
		{
			const char* sym[] = { " + ", " - ", " * ", " / ", " % ", " ^ " };
			ss << "local " << reg(A) << " = " << reg(B) << sym[op - 33] << reg(C) << "\n";
			break;
		}
		case 39: case 40: case 41: case 42: case 43:
		{
			const char* sym[] = { " + ", " - ", " * ", " / ", " % " };
			ss << "local " << reg(A) << " = " << reg(B) << sym[op - 39] << key_of((std::uint32_t)C) << "\n";
			break;
		}
		case 44:
		{
			const char* sym[] = { " + ", " - ", " * ", " / ", " % ", " ^ " };
			ss << "local " << reg(A) << " = " << reg(B) << sym[op - 39] << key_of((std::uint32_t)C) << "\n";
			break;
		}
		case LOP_JUMP:
		case LOP_JUMPBACK:
		case 11:
		case 68:
		case 73:
		case 89:
			break;
		case LOP_JUMPIF:
			if (D != 0 && D != 1) ss << "if " << reg(A) << " then -- " << D << "\n";
			break;
		case LOP_JUMPIFNOT:
			if (D != 0 && D != 1) ss << "if not " << reg(A) << " then -- " << D << "\n";
			break;
		case LOP_FORGLOOP:
		case 59:
		case 61:
			ss << "for " << reg(A) << " do\n";
			break;
		case 56:
			ss << "for " << reg(A + 2) << " = " << reg(A + 2) << ", " << reg(A) << ", " << reg(A + 1) << " do\n";
			break;
		case 57:
			break;
		case LOP_GETVARARGS:
			ss << "local " << reg(A) << " = ...\n";
			break;
		case 77:
		{
			const bool neg = (aux >> 31) != 0;
			if (neg) ss << "if " << reg(A) << " ~= nil then -- " << D << "\n";
			else ss << "if " << reg(A) << " == nil then -- " << D << "\n";
			break;
		}
		case 78:
		{
			const bool neg = (aux >> 31) != 0;
			ss << "if " << (neg ? "not (" : "") << reg(A) << " == " << ((aux & 1) ? "true" : "false") << (neg ? ")" : "") << " then -- " << D << "\n";
			break;
		}
		case 79:
		case 80:
		{
			const bool neg = (aux >> 31) != 0;
			ss << "if " << (neg ? "not (" : "") << reg(A) << " == " << key_of(aux & 0xffffffu) << (neg ? ")" : "") << " then -- " << D << "\n";
			break;
		}
		case 27: case 28: case 29: case 30: case 31: case 32:
		{
			const char* cmp[] = { " == ", " <= ", " < ", " ~= ", " > ", " >= " };
			ss << "if " << reg(A) << cmp[op - 27] << reg((int)(aux & 0xff)) << " then -- " << D << "\n";
			break;
		}
		case 67:
		case 69:
		case 60:
		case 74:
		case 75:
		case 76:
		case 90:
		case 92:
			break;
		case 71:
			ss << "local " << reg(A) << " = " << key_of((std::uint32_t)B) << " - " << reg(C) << "\n";
			break;
		case 72:
			ss << "local " << reg(A) << " = " << key_of((std::uint32_t)B) << " / " << reg(C) << "\n";
			break;
		case 81:
			ss << "local " << reg(A) << " = " << reg(B) << " // " << reg(C) << "\n";
			break;
		case 82:
			ss << "local " << reg(A) << " = " << reg(B) << " // " << key_of((std::uint32_t)C) << "\n";
			break;
		default:
			ss << "-- op " << op << " A=" << A << " B=" << B << " C=" << C << "\n";
			break;
		}
	}
	return fold_locals(std::move(ss).str());
}

bool closure_line(const std::string& line, std::string& reg, unsigned& id)
{
	const std::string mark = " = function() end -- proto ";
	const auto eq = line.find(mark);
	if (eq == std::string::npos || eq == 0) return false;
	size_t b = 0;
	if (line.compare(0, 6, "local ") == 0) b = 6;
	if (eq <= b) return false;
	reg = line.substr(b, eq - b);
	if (!is_ident(reg)) return false;
	const char* p = line.c_str() + eq + mark.size();
	char* end = nullptr;
	const unsigned long v = std::strtoul(p, &end, 10);
	if (end == p) return false;
	id = (unsigned)v;
	return true;
}

bool name_assign(const std::string& line, const std::string& reg, std::string& name)
{
	const auto eq = line.find(" = ");
	if (eq == std::string::npos || eq == 0) return false;
	if (line.compare(eq + 3, reg.size(), reg) != 0) return false;
	if (eq + 3 + reg.size() != line.size()) return false;
	name = line.substr(0, eq);
	if (name.empty()) return false;
	const unsigned char c0 = (unsigned char)name[0];
	if (!((c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z') || c0 == '_')) return false;
	for (unsigned char c : name) {
		if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
	}
	return true;
}

std::string splice_closures(const std::string& text, std::vector<std::string>& bodies, std::vector<char>& used)
{
	std::string out;
	std::size_t i = 0;
	while (i < text.size()) {
		std::size_t eol = text.find('\n', i);
		if (eol == std::string::npos) eol = text.size();
		std::string line = text.substr(i, eol - i);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		const std::size_t next = eol < text.size() ? eol + 1 : text.size();
		std::string reg;
		unsigned id = 0;
		if (closure_line(line, reg, id) && id < bodies.size() && !used[id]) {
			std::size_t scan = next;
			std::string mid;
			int mode = 0;
			std::string fname;
			std::string hit;
			std::string raw;
			std::size_t hit_end = next;
			for (int n = 0; n < 3 && scan < text.size(); ++n) {
				std::size_t eol2 = text.find('\n', scan);
				if (eol2 == std::string::npos) eol2 = text.size();
				std::string nxt = text.substr(scan, eol2 - scan);
				if (!nxt.empty() && nxt.back() == '\r') nxt.pop_back();
				const std::size_t after = eol2 < text.size() ? eol2 + 1 : text.size();
				if (name_assign(nxt, reg, fname)) {
					mode = 1;
					hit_end = after;
					break;
				}
				const std::string tail = " = " + reg;
				if (nxt.size() > tail.size() && nxt.compare(nxt.size() - tail.size(), tail.size(), tail) == 0) {
					mode = 2;
					hit = nxt.substr(0, nxt.size() - reg.size());
					hit_end = after;
					break;
				}
				int hits = 0;
				std::size_t at = 0;
				for (std::size_t k = 0; k + reg.size() <= nxt.size(); ++k) {
					if (nxt.compare(k, reg.size(), reg) != 0) continue;
					const unsigned char before = k ? (unsigned char)nxt[k - 1] : 0;
					const unsigned char afterc = k + reg.size() < nxt.size() ? (unsigned char)nxt[k + reg.size()] : 0;
					const bool b_ok = before == '(' || before == ',' || before == ' ';
					const bool a_ok = afterc == ')' || afterc == ',' || afterc == 0;
					if (!b_ok || !a_ok) continue;
					if (hits == 0) at = k;
					++hits;
					k += reg.size() - 1;
				}
				if (hits) {
					mode = 3;
					raw = nxt;
					hit = nxt;
					if (hits == 1) hit.insert(at, "\x01");
					else hit.clear();
					hit_end = after;
					break;
				}
				std::string reg2;
				unsigned id2 = 0;
				if (closure_line(nxt, reg2, id2)) break;
				mid += nxt;
				mid.push_back('\n');
				scan = after;
			}
			if (mode) {
				used[id] = 1;
				std::string inner = splice_closures(bodies[id], bodies, used);
				if (inner.empty() || inner.back() != '\n') inner.push_back('\n');
				bool again = false;
				if (mode == 3) {
					auto ident = [](unsigned char c) {
						return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
					};
					for (std::size_t k = hit_end; k + reg.size() <= text.size(); ++k) {
						if (text.compare(k, reg.size(), reg) != 0) continue;
						const unsigned char b = k ? (unsigned char)text[k - 1] : 0;
						const unsigned char a = k + reg.size() < text.size() ? (unsigned char)text[k + reg.size()] : 0;
						if (ident(b) || ident(a)) continue;
						std::size_t s = text.rfind('\n', k == 0 ? 0 : k - 1);
						s = s == std::string::npos ? 0 : s + 1;
						while (s < text.size() && (text[s] == ' ' || text[s] == '\t')) ++s;
						if (text.compare(s, 6, "local ") == 0) s += 6;
						if (text.compare(s, reg.size(), reg) == 0) {
							const unsigned char nxt = s + reg.size() < text.size() ? (unsigned char)text[s + reg.size()] : 0;
							if (nxt == ' ' || nxt == '=' || nxt == '\n' || nxt == '\r' || nxt == 0) break;
						}
						again = true;
						break;
					}
				}
				out += mid;
				if (mode == 3 && (again || hit.empty())) {
					out += "local ";
					out += reg;
					out += " = function()\n";
					out += inner;
					out += "end\n";
					out += raw;
					out.push_back('\n');
				} else if (mode == 1) {
					out += "function ";
					out += fname;
					out += "()\n";
					out += inner;
					out += "end\n";
				} else if (mode == 2) {
					out += hit;
					out += "function()\n";
					out += inner;
					out += "end\n";
				} else {
					const auto mark = hit.find('\x01');
					out.append(hit, 0, mark);
					out += "function()\n";
					out += inner;
					out += "end";
					out.append(hit, mark + 1 + reg.size(), std::string::npos);
					out.push_back('\n');
				}
				i = hit_end;
				continue;
			}
			used[id] = 1;
			std::string inner = splice_closures(bodies[id], bodies, used);
			if (inner.empty() || inner.back() != '\n') inner.push_back('\n');
			out += "local ";
			out += reg;
			out += " = function()\n";
			out += inner;
			out += "end\n";
			i = next;
			continue;
		}
		out += line;
		out.push_back('\n');
		i = next;
	}
	return out;
}

std::string DecompileLuau(const std::vector<std::uint8_t>& bc, const char* name)
{
	std::ostringstream ss;
	ss << "-- decompiled with hriskido\n";
	ss << "-- chunk: " << (name ? name : "script") << "\n";

	if (!LooksLikeLuau(bc))
	{
		ss << "-- not Luau bytecode (head: " << HexHead(bc) << ")\n";
		ss << "-- maybe signed/encrypted; need RSB1+zstd or version 3..16\n";
		return ss.str();
	}

	Reader r{ bc.data(), bc.data() + bc.size() };
	std::uint8_t version = 0;
	r.U8(version);
	ss << "-- luau version: " << static_cast<unsigned>(version) << "\n";

	if (version == 0)
	{
		ss << "--[[\n" << std::string(reinterpret_cast<const char*>(r.p), r.Left()) << "\n--]]\n";
		return ss.str();
	}

	std::uint8_t types_ver = 0;
	if (version >= 4)
	{
		if (!r.U8(types_ver))
			return ss.str() + "-- bad types version\n";
		ss << "-- types version: " << static_cast<unsigned>(types_ver) << "\n";
	}

	std::uint32_t string_count = 0;
	if (!r.VarInt(string_count) || string_count > 2'000'000 || string_count > r.Left())
	{
		ss << "-- failed string table\n";
		return ss.str();
	}

	std::vector<std::string> strings;
	strings.reserve(string_count);
	for (std::uint32_t i = 0; i < string_count; ++i)
	{
		std::string s;
		if (!r.String(s))
		{
			ss << "-- truncated strings at " << i << "\n";
			return ss.str();
		}
		strings.push_back(std::move(s));
	}

	if (types_ver == 3)
	{
		std::uint8_t idx = 0;
		if (!r.U8(idx)) return ss.str() + "-- bad userdata map\n";
		while (idx != 0)
		{
			std::uint32_t namei = 0;
			if (!r.VarInt(namei)) return ss.str() + "-- bad userdata name\n";
			if (!r.U8(idx)) return ss.str() + "-- bad userdata map\n";
		}
	}

	std::uint32_t proto_count = 0;
	if (!r.VarInt(proto_count) || proto_count == 0 || proto_count > 200000 || proto_count > r.Left())
	{
		ss << "-- bad proto count\n";
		return ss.str();
	}

	std::vector<ProtoView> protos(proto_count);
	for (std::uint32_t i = 0; i < proto_count; ++i)
	{
		if (!SkipProtoBody(r, version, &protos[i]))
		{
			ss << "-- failed proto " << i << "\n";
			ss << "\nlocal _K = {\n";
			const size_t shown = std::min<size_t>(strings.size(), k_max_dump_strings);
			for (size_t si = 0; si < shown; ++si)
				ss << "  [" << (si + 1) << "] = " << EscapeLua(strings[si]) << ",\n";
			ss << "}\n";
			if (shown < strings.size())
				ss << "-- truncated: " << (strings.size() - shown) << " more strings\n";
			ss << "return _K\n";
			return ss.str();
		}
		ResolveStringConstants(protos[i], strings);
	}

	std::uint32_t main_id = 0;
	if (!r.VarInt(main_id) || main_id >= proto_count)
	{
		ss << "-- bad main proto id\n";
		return ss.str();
	}

	auto key = RecoverEncodingKey(protos[main_id].code);
	const int enc = key ? *key : 203;
	ss << "-- encoding key: " << enc << (key ? "" : " (guess)") << "\n";
	ss << "-- protos: " << proto_count << "  main: " << main_id << "\n\n";

	std::vector<std::string> bodies(proto_count);
	for (std::uint32_t i = 0; i < proto_count; ++i) {
		int use = enc;
		if (i != main_id) {
			auto sub = RecoverEncodingKey(protos[i].code);
			if (sub) use = *sub;
		}
		bodies[i] = LiftProto(protos[i], use, strings);
	}
	std::vector<char> used(proto_count, 0);
	ss << splice_closures(bodies[main_id], bodies, used);
	for (std::uint32_t i = 0; i < proto_count; ++i) {
		if (i == main_id || used[i]) continue;
		ss << "\n-- <proto " << i << ">\n";
		ss << splice_closures(bodies[i], bodies, used);
	}

	return std::move(ss).str();
}

std::string DisassembleLuau(const std::vector<std::uint8_t>& bc, const char* name)
{
	std::ostringstream ss;
	ss << "-- disassembled with hriskido\n";
	ss << "-- chunk: " << (name ? name : "script") << "\n";
	if (!LooksLikeLuau(bc))
	{
		ss << "-- not Luau bytecode (head: " << HexHead(bc) << ")\n";
		return ss.str();
	}

	Reader r{ bc.data(), bc.data() + bc.size() };
	std::uint8_t version = 0;
	r.U8(version);
	ss << "-- luau version: " << static_cast<unsigned>(version) << "\n";
	if (version == 0)
	{
		ss << std::string(reinterpret_cast<const char*>(r.p), r.Left()) << "\n";
		return ss.str();
	}

	std::uint8_t types_ver = 0;
	if (version >= 4)
	{
		if (!r.U8(types_ver))
			return ss.str() + "-- bad types version\n";
		ss << "-- types version: " << static_cast<unsigned>(types_ver) << "\n";
	}

	std::uint32_t string_count = 0;
	if (!r.VarInt(string_count) || string_count > 2'000'000 || string_count > r.Left())
		return ss.str() + "-- failed string table\n";

	std::vector<std::string> strings;
	strings.reserve(string_count);
	for (std::uint32_t i = 0; i < string_count; ++i)
	{
		std::string s;
		if (!r.String(s))
			return ss.str() + "-- truncated strings\n";
		strings.push_back(std::move(s));
	}

	if (types_ver == 3)
	{
		std::uint8_t idx = 0;
		if (!r.U8(idx)) return ss.str() + "-- bad userdata map\n";
		while (idx != 0)
		{
			std::uint32_t namei = 0;
			if (!r.VarInt(namei)) return ss.str() + "-- bad userdata name\n";
			if (!r.U8(idx)) return ss.str() + "-- bad userdata map\n";
		}
	}

	std::uint32_t proto_count = 0;
	if (!r.VarInt(proto_count) || proto_count == 0 || proto_count > 200000 || proto_count > r.Left())
		return ss.str() + "-- bad proto count\n";

	std::vector<ProtoView> protos(proto_count);
	for (std::uint32_t i = 0; i < proto_count; ++i)
	{
		if (!SkipProtoBody(r, version, &protos[i]))
			return ss.str() + "-- failed proto\n";
		ResolveStringConstants(protos[i], strings);
	}

	ss << "-- strings: " << strings.size() << "  protos: " << proto_count << "\n";
	const size_t shown = std::min<size_t>(strings.size(), k_max_dump_strings);
	for (size_t i = 0; i < shown; ++i)
		ss << "-- K[" << (i + 1) << "] = " << EscapeLua(strings[i]) << "\n";

	for (std::uint32_t i = 0; i < proto_count; ++i)
	{
		auto key = RecoverEncodingKey(protos[i].code);
		const int enc = key ? *key : 203;
		ss << "\n-- proto " << i
			<< " stack=" << static_cast<unsigned>(protos[i].maxstack)
			<< " params=" << static_cast<unsigned>(protos[i].numparams)
			<< " code=" << protos[i].code.size()
			<< " key=" << enc << "\n";
		const size_t last = std::min<size_t>(protos[i].code.size(), k_max_lift_insns);
		for (size_t pc = 0; pc < last; ++pc)
		{
			const std::uint32_t insn = protos[i].code[pc];
			const int op = DecodeOp(insn, enc);
			const int A = static_cast<int>((insn >> 8) & 0xFF);
			const int B = static_cast<int>((insn >> 16) & 0xFF);
			const int C = static_cast<int>((insn >> 24) & 0xFF);
			char buf[96];
			std::snprintf(buf, sizeof(buf), "  [%04zu] %08X  op=%d A=%d B=%d C=%d\n", pc, insn, op, A, B, C);
			ss << buf;
		}
	}
	return std::move(ss).str();
}

} // namespace

namespace LuauLift
{
std::string Decompile(const std::vector<std::uint8_t>& bc, const char* name)
{
	return DecompileLuau(bc, name);
}

std::string Disassemble(const std::vector<std::uint8_t>& bc, const char* name)
{
	return DisassembleLuau(bc, name);
}
}

