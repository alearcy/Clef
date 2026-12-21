// D139: Dettato's grouper decode (Apache-2.0, KobiMusic; modified: ported to C++). See DettatoGrouper.h.
#include "DettatoGrouper.h"
#include "DettatoFrontEnd.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <tuple>

namespace composer::dettato
{
namespace
{
constexpr int keyCount = 88;
constexpr int embedWidth = 32, noteStateWidth = 176;
constexpr double inf = std::numeric_limits<double>::infinity();

struct Entry
{
    const char* name;
    int program;
    std::initializer_list<const char*> families;
};
const Entry table[instrumentCount] = {
    { "piano", 0, { "keys" } }, { "electric_piano", 4, { "keys" } }, { "harpsichord", 6, { "keys" } }, { "clavinet", 7, { "keys" } },
    { "harp", 46, { "keys", "plucked" } }, { "celesta", 8, { "mallets", "keys" } }, { "glockenspiel", 9, { "mallets" } },
    { "music_box", 10, { "mallets" } }, { "vibraphone", 11, { "mallets" } }, { "marimba", 12, { "mallets" } },
    { "xylophone", 13, { "mallets" } }, { "tubular_bells", 14, { "mallets" } }, { "dulcimer", 15, { "plucked", "mallets" } },
    { "kalimba", 108, { "mallets" } }, { "tinkle_bell", 112, { "mallets" } }, { "steel_drums", 114, { "mallets" } },
    { "organ", 16, { "organ" } }, { "church_organ", 19, { "organ" } }, { "reed_organ", 20, { "organ" } }, { "accordion", 21, { "organ" } },
    { "harmonica", 22, { "organ", "reeds" } }, { "acoustic_guitar", 24, { "plucked" } }, { "electric_guitar", 26, { "plucked" } },
    { "sitar", 104, { "plucked" } }, { "banjo", 105, { "plucked" } }, { "shamisen", 106, { "plucked" } }, { "koto", 107, { "plucked" } },
    { "double_bass", 32, { "bass", "strings" } }, { "electric_bass", 33, { "bass" } }, { "synth_bass", 38, { "bass", "synth" } },
    { "violin", 40, { "strings" } }, { "viola", 41, { "strings" } }, { "cello", 42, { "strings" } }, { "string_ensemble", 44, { "strings" } },
    { "synth_strings", 50, { "strings", "synth" } }, { "voice", 52, { "voice" } }, { "synth_voice", 54, { "voice", "synth" } },
    { "trumpet", 56, { "brass" } }, { "trombone", 57, { "brass" } }, { "tuba", 58, { "brass" } }, { "french_horn", 60, { "brass" } },
    { "brass_section", 61, { "brass" } }, { "synth_brass", 62, { "brass", "synth" } }, { "soprano_sax", 64, { "reeds" } },
    { "alto_sax", 65, { "reeds" } }, { "tenor_sax", 66, { "reeds" } }, { "baritone_sax", 67, { "reeds" } }, { "oboe", 68, { "reeds" } },
    { "english_horn", 69, { "reeds" } }, { "bassoon", 70, { "reeds" } }, { "clarinet", 71, { "reeds" } }, { "bagpipe", 109, { "reeds" } },
    { "shanai", 111, { "reeds" } }, { "piccolo", 72, { "flutes" } }, { "flute", 73, { "flutes" } }, { "recorder", 74, { "flutes" } },
    { "pan_flute", 75, { "flutes" } }, { "blown_bottle", 76, { "flutes" } }, { "shakuhachi", 77, { "flutes" } }, { "whistle", 78, { "flutes" } },
    { "ocarina", 79, { "flutes" } }, { "orchestra_hit", 55, { "synth" } }, { "synth_lead", 80, { "synth" } }, { "synth_pad", 88, { "synth" } },
    { "synth_fx", 96, { "synth" } }, { "timpani", 47, { "percussion" } }, { "agogo", 113, { "percussion" } },
    { "woodblock", 115, { "percussion" } }, { "taiko", 116, { "percussion" } }, { "melodic_tom", 117, { "percussion" } },
    { "synth_drum", 118, { "percussion", "synth" } }, { "reverse_cymbal", 119, { "percussion" } }, { "sound_effect", 120, { "sfx" } } };

// instruments.CREDIT: 1 for the right instrument, 0.5 for one sharing a family.
const std::vector<double>& credit()
{
    static const auto c = []
    {
        std::vector<double> m(instrumentCount * instrumentCount);
        for (int a = 0; a < instrumentCount; ++a)
            for (int b = 0; b < instrumentCount; ++b)
            {
                auto shared = false;
                for (const auto* fa : table[a].families)
                    for (const auto* fb : table[b].families) shared = shared || std::string(fa) == fb;
                m[static_cast<size_t>(a * instrumentCount + b)] = a == b ? 1.0 : shared ? 0.5 : 0.0;
            }
        return m;
    }();
    return c;
}

// ------------------------------------------------------------------------------------------- scipy reproductions
// scipy.cluster.hierarchy.linkage(method="average") (nn-chain, then sorted by height and relabelled) and
// fcluster(criterion="distance"), on a dense symmetric distance matrix. -> 0-based flat cluster per point.
std::vector<int> averageLinkageClusters(std::vector<double> D, int n, double cut)
{
    if (n == 1) return { 0 };
    struct Merge { int x, y; double h; int size; };
    std::vector<Merge> Z;
    std::vector<int> size(static_cast<size_t>(n), 1), chain(static_cast<size_t>(n));
    int chainLength = 0;
    const auto d = [&](int i, int j) -> double& { return D[static_cast<size_t>(i * n + j)]; };
    for (int k = 0; k < n - 1; ++k)
    {
        int x = 0, y = 0;
        double current = inf;
        if (chainLength == 0)
        {
            chainLength = 1;
            for (int i = 0; i < n; ++i)
                if (size[static_cast<size_t>(i)] > 0) { chain[0] = i; break; }
        }
        while (true)
        {
            x = chain[static_cast<size_t>(chainLength - 1)];
            if (chainLength > 1) { y = chain[static_cast<size_t>(chainLength - 2)]; current = d(x, y); }
            else current = inf;
            for (int i = 0; i < n; ++i)
            {
                if (size[static_cast<size_t>(i)] == 0 || x == i) continue;
                if (d(x, i) < current) { current = d(x, i); y = i; }
            }
            if (chainLength > 1 && y == chain[static_cast<size_t>(chainLength - 2)]) break;
            chain[static_cast<size_t>(chainLength++)] = y;
        }
        chainLength -= 2;
        if (x > y) std::swap(x, y);
        const auto nx = size[static_cast<size_t>(x)], ny = size[static_cast<size_t>(y)];
        Z.push_back({ x, y, current, nx + ny });
        size[static_cast<size_t>(x)] = 0;
        size[static_cast<size_t>(y)] = nx + ny;
        for (int i = 0; i < n; ++i)
        {
            if (size[static_cast<size_t>(i)] == 0 || i == y) continue;
            const auto v = (nx * d(i, x) + ny * d(i, y)) / (nx + ny);
            d(i, y) = v;
            d(y, i) = v;
        }
    }
    std::stable_sort(Z.begin(), Z.end(), [](const Merge& a, const Merge& b) { return a.h < b.h; });
    // _hierarchy.label: union-find relabelling, new clusters numbered n, n + 1, ...
    std::vector<int> parent(static_cast<size_t>(2 * n - 1));
    std::iota(parent.begin(), parent.end(), 0);
    const auto find = [&](int v)
    {
        while (parent[static_cast<size_t>(v)] != v) v = parent[static_cast<size_t>(v)];
        return v;
    };
    for (int i = 0; i < n - 1; ++i)
    {
        const auto rx = find(Z[static_cast<size_t>(i)].x), ry = find(Z[static_cast<size_t>(i)].y);
        Z[static_cast<size_t>(i)].x = std::min(rx, ry);
        Z[static_cast<size_t>(i)].y = std::max(rx, ry);
        parent[static_cast<size_t>(rx)] = n + i;
        parent[static_cast<size_t>(ry)] = n + i;
    }
    // get_max_dist_for_each_cluster, then cluster_monocrit (preorder, left first).
    std::vector<double> maxDist(static_cast<size_t>(n - 1));
    for (int i = 0; i < n - 1; ++i)
    {
        auto m = Z[static_cast<size_t>(i)].h;
        for (const auto c : { Z[static_cast<size_t>(i)].x, Z[static_cast<size_t>(i)].y })
            if (c >= n) m = std::max(m, maxDist[static_cast<size_t>(c - n)]);
        maxDist[static_cast<size_t>(i)] = m;
    }
    std::vector<int> labels(static_cast<size_t>(n)), node(static_cast<size_t>(n));
    std::vector<uint8_t> visited(static_cast<size_t>(2 * n - 1));
    int k = 0, clusters = 0, ms = -1;
    node[0] = 2 * n - 2;
    while (k >= 0)
    {
        const auto root = node[static_cast<size_t>(k)] - n;
        const auto lc = Z[static_cast<size_t>(root)].x, rc = Z[static_cast<size_t>(root)].y;
        if (ms == -1 && maxDist[static_cast<size_t>(root)] <= cut) { ms = k; ++clusters; }
        if (lc >= n && !visited[static_cast<size_t>(lc)]) { visited[static_cast<size_t>(lc)] = 1; node[static_cast<size_t>(++k)] = lc; continue; }
        if (lc < n) { if (ms == -1) ++clusters; labels[static_cast<size_t>(lc)] = clusters; }
        if (rc >= n && !visited[static_cast<size_t>(rc)]) { visited[static_cast<size_t>(rc)] = 1; node[static_cast<size_t>(++k)] = rc; continue; }
        if (rc < n) { if (ms == -1) ++clusters; labels[static_cast<size_t>(rc)] = clusters; }
        if (ms == k) ms = -1;
        --k;
    }
    for (auto& l : labels) --l;
    return labels;
}

// scipy.optimize.linear_sum_assignment (rectangular_lsap.cpp, Crouse's shortest augmenting path), minimising.
// -> (row, column) pairs sorted by row.
std::vector<std::pair<int, int>> linearSumAssignment(std::vector<double> cost, int nr, int nc)
{
    auto transpose = false;
    if (nc < nr)
    {
        std::vector<double> t(cost.size());
        for (int i = 0; i < nr; ++i)
            for (int j = 0; j < nc; ++j) t[static_cast<size_t>(j * nr + i)] = cost[static_cast<size_t>(i * nc + j)];
        cost = t;
        std::swap(nr, nc);
        transpose = true;
    }
    std::vector<double> u(static_cast<size_t>(nr)), v(static_cast<size_t>(nc)), shortest(static_cast<size_t>(nc));
    std::vector<int> path(static_cast<size_t>(nc), -1), col4row(static_cast<size_t>(nr), -1), row4col(static_cast<size_t>(nc), -1),
        remaining(static_cast<size_t>(nc));
    std::vector<uint8_t> SR(static_cast<size_t>(nr)), SC(static_cast<size_t>(nc));
    for (int curRow = 0; curRow < nr; ++curRow)
    {
        double minVal = 0;
        int numRemaining = nc;
        for (int it = 0; it < nc; ++it) remaining[static_cast<size_t>(it)] = nc - it - 1;
        std::fill(SR.begin(), SR.end(), 0);
        std::fill(SC.begin(), SC.end(), 0);
        std::fill(shortest.begin(), shortest.end(), inf);
        int sink = -1, i = curRow;
        while (sink == -1)
        {
            int index = -1;
            double lowest = inf;
            SR[static_cast<size_t>(i)] = 1;
            for (int it = 0; it < numRemaining; ++it)
            {
                const auto j = remaining[static_cast<size_t>(it)];
                const auto r = minVal + cost[static_cast<size_t>(i * nc + j)] - u[static_cast<size_t>(i)] - v[static_cast<size_t>(j)];
                if (r < shortest[static_cast<size_t>(j)]) { path[static_cast<size_t>(j)] = i; shortest[static_cast<size_t>(j)] = r; }
                if (shortest[static_cast<size_t>(j)] < lowest || (shortest[static_cast<size_t>(j)] == lowest && row4col[static_cast<size_t>(j)] == -1))
                {
                    lowest = shortest[static_cast<size_t>(j)];
                    index = it;
                }
            }
            minVal = lowest;
            if (minVal == inf || index < 0) return {};
            const auto j = remaining[static_cast<size_t>(index)];
            if (row4col[static_cast<size_t>(j)] == -1) sink = j;
            else i = row4col[static_cast<size_t>(j)];
            SC[static_cast<size_t>(j)] = 1;
            remaining[static_cast<size_t>(index)] = remaining[static_cast<size_t>(--numRemaining)];
        }
        u[static_cast<size_t>(curRow)] += minVal;
        for (int r = 0; r < nr; ++r)
            if (SR[static_cast<size_t>(r)] && r != curRow) u[static_cast<size_t>(r)] += minVal - shortest[static_cast<size_t>(col4row[static_cast<size_t>(r)])];
        for (int c = 0; c < nc; ++c)
            if (SC[static_cast<size_t>(c)]) v[static_cast<size_t>(c)] -= minVal - shortest[static_cast<size_t>(c)];
        auto j = sink;
        while (true)
        {
            const auto r = path[static_cast<size_t>(j)];
            row4col[static_cast<size_t>(j)] = r;
            std::swap(col4row[static_cast<size_t>(r)], j);
            if (r == curRow) break;
        }
    }
    std::vector<std::pair<int, int>> out;
    for (int r = 0; r < nr; ++r)
        out.push_back(transpose ? std::pair<int, int>(col4row[static_cast<size_t>(r)], r) : std::pair<int, int>(r, col4row[static_cast<size_t>(r)]));
    std::sort(out.begin(), out.end());
    return out;
}

template <typename T>
std::vector<double> normalisedRows(const T* x, size_t rows, size_t width)
{
    std::vector<double> out(rows * width);
    for (size_t r = 0; r < rows; ++r)
    {
        double norm = 0;
        for (size_t c = 0; c < width; ++c) norm += static_cast<double>(x[r * width + c]) * static_cast<double>(x[r * width + c]);
        norm = std::max(std::sqrt(norm), 1e-9);
        for (size_t c = 0; c < width; ++c) out[r * width + c] = static_cast<double>(x[r * width + c]) / norm;
    }
    return out;
}

// np.unique(values, return_inverse=True)
std::vector<int> uniqueInverse(const std::vector<int>& values, std::vector<int>& unique)
{
    unique = values;
    std::sort(unique.begin(), unique.end());
    unique.erase(std::unique(unique.begin(), unique.end()), unique.end());
    std::vector<int> inv(values.size());
    for (size_t i = 0; i < values.size(); ++i)
        inv[i] = static_cast<int>(std::lower_bound(unique.begin(), unique.end(), values[i]) - unique.begin());
    return inv;
}

struct Predictions
{
    std::vector<float> probs, emb;    // [n][73], [n][32]
    std::vector<_Float16> state;      // [n][176]
    struct Window { double start; std::vector<int> notes; std::vector<_Float16> emb, probs; };
    std::vector<Window> windows;
};

// decode._cluster: one window's average-linkage clusters on embedding and instrument distances.
std::vector<int> clusterWindow(const Predictions::Window& w, double tau, double lam)
{
    const auto m = w.notes.size();
    if (m == 1) return { 0 };
    std::vector<float> e(w.emb.begin(), w.emb.end()), p(w.probs.begin(), w.probs.end());
    std::vector<float> pn(p.size());
    for (size_t r = 0; r < m; ++r)
    {
        float norm = 0;
        for (int c = 0; c < instrumentCount; ++c) norm += p[r * instrumentCount + c] * p[r * instrumentCount + c];
        norm = std::max(std::sqrt(norm), 1e-9f);
        for (int c = 0; c < instrumentCount; ++c) pn[r * instrumentCount + c] = p[r * instrumentCount + c] / norm;
    }
    std::vector<float> Dm(m * m);
    for (size_t a = 0; a < m; ++a)
        for (size_t b = 0; b < m; ++b)
        {
            float ee = 0, pp = 0;
            for (int c = 0; c < embedWidth; ++c) ee += e[a * embedWidth + c] * e[b * embedWidth + c];
            for (int c = 0; c < instrumentCount; ++c) pp += pn[a * instrumentCount + c] * pn[b * instrumentCount + c];
            Dm[a * m + b] = (1.0f - ee) + static_cast<float>(lam) * (1.0f - pp);
        }
    std::vector<double> D(m * m);
    for (size_t a = 0; a < m; ++a)
        for (size_t b = 0; b < m; ++b)
            D[a * m + b] = a == b ? 0.0 : static_cast<double>(std::max((Dm[a * m + b] + Dm[b * m + a]) / 2.0f, 0.0f));
    return averageLinkageClusters(std::move(D), static_cast<int>(m), tau);
}

// decode.group_chain: per-window clusters chained across windows by shared notes -> tracklet per note (-1 none).
std::vector<int> groupChain(const Predictions& P, const std::vector<double>& on, double tau, double lam)
{
    const auto n = on.size();
    std::vector<int> track(n, -1), owner(n, -1);
    std::vector<double> bestW(n, -1.0);
    int glob = 0;
    std::vector<size_t> order(P.windows.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return P.windows[a].start < P.windows[b].start; });
    for (const auto wi : order)
    {
        const auto& w = P.windows[wi];
        if (w.notes.empty()) continue;
        const auto lab = clusterWindow(w, tau, lam);
        const auto nl = *std::max_element(lab.begin(), lab.end()) + 1;
        std::vector<int> globOf(static_cast<size_t>(nl), -1);
        std::vector<int> prevIds;
        for (const auto s : w.notes)
            if (owner[static_cast<size_t>(s)] >= 0) prevIds.push_back(owner[static_cast<size_t>(s)]);
        if (!prevIds.empty())
        {
            std::vector<int> gids;
            uniqueInverse(prevIds, gids);
            std::vector<double> ov(static_cast<size_t>(nl) * gids.size());
            for (size_t q = 0; q < w.notes.size(); ++q)
            {
                const auto prev = owner[static_cast<size_t>(w.notes[q])];
                if (prev < 0) continue;
                const auto g = std::lower_bound(gids.begin(), gids.end(), prev) - gids.begin();
                ov[static_cast<size_t>(lab[q]) * gids.size() + static_cast<size_t>(g)] += 1;
            }
            std::vector<double> negative(ov.size());
            for (size_t i = 0; i < ov.size(); ++i) negative[i] = -ov[i];
            for (const auto& [r, c] : linearSumAssignment(negative, nl, static_cast<int>(gids.size())))
                if (ov[static_cast<size_t>(r) * gids.size() + static_cast<size_t>(c)] > 0) globOf[static_cast<size_t>(r)] = gids[static_cast<size_t>(c)];
        }
        for (auto& g : globOf)
            if (g < 0) g = glob++;
        for (size_t q = 0; q < w.notes.size(); ++q)
        {
            const auto s = static_cast<size_t>(w.notes[q]);
            const auto g = globOf[static_cast<size_t>(lab[q])];
            owner[s] = g;
            const auto wt = std::clamp(1.0 - std::abs((on[s] - w.start) / groupWindow - 0.5) * 2.0, 0.05, 1.0);
            if (wt > bestW[s]) { track[s] = g; bestW[s] = wt; }
        }
    }
    return track;
}

// decode._agglo: size-weighted average linkage of groups until the closest pair is farther than tau2.
std::vector<int> agglomerate(std::vector<std::pair<std::vector<double>, double>> spaces, std::vector<double> size, int widthE,
                             int widthP, double tau2, int cap = 600)
{
    const auto M = static_cast<int>(size.size());
    std::vector<int> lab(static_cast<size_t>(M));
    std::iota(lab.begin(), lab.end(), 0);
    if (M < 2) return lab;
    const int widths[2] = { widthE, widthP };
    const auto dist = [&](int i, int j)
    {
        double s = 0;
        for (size_t k = 0; k < spaces.size(); ++k)
        {
            const auto w = widths[k];
            double dot = 0;
            for (int c = 0; c < w; ++c) dot += spaces[k].first[static_cast<size_t>(i * w + c)] * spaces[k].first[static_cast<size_t>(j * w + c)];
            s += spaces[k].second * (1.0 - dot);
        }
        return s;
    };
    std::vector<double> Dm(static_cast<size_t>(M * M));
    for (int i = 0; i < M; ++i)
        for (int j = 0; j < M; ++j) Dm[static_cast<size_t>(i * M + j)] = i == j ? inf : dist(i, j);
    std::vector<uint8_t> alive(static_cast<size_t>(M), 1);
    if (M > cap)
    {
        std::vector<int> bySize(static_cast<size_t>(M));
        std::iota(bySize.begin(), bySize.end(), 0);
        std::stable_sort(bySize.begin(), bySize.end(), [&](int a, int b) { return size[static_cast<size_t>(a)] > size[static_cast<size_t>(b)]; });
        for (size_t r = static_cast<size_t>(cap); r < bySize.size(); ++r)
            for (int c = 0; c < M; ++c)
            {
                Dm[static_cast<size_t>(bySize[r] * M + c)] = inf;
                Dm[static_cast<size_t>(c * M + bySize[r])] = inf;
            }
    }
    while (true)
    {
        const auto k = static_cast<int>(std::min_element(Dm.begin(), Dm.end()) - Dm.begin());
        const auto i = k / M, j = k % M;
        if (!std::isfinite(Dm[static_cast<size_t>(k)]) || Dm[static_cast<size_t>(k)] > tau2) break;
        const auto si = size[static_cast<size_t>(i)], sj = size[static_cast<size_t>(j)];
        for (size_t s = 0; s < spaces.size(); ++s)
            for (int c = 0; c < widths[s]; ++c)
            {
                auto& mi = spaces[s].first[static_cast<size_t>(i * widths[s] + c)];
                mi = (si * mi + sj * spaces[s].first[static_cast<size_t>(j * widths[s] + c)]) / (si + sj);
            }
        size[static_cast<size_t>(i)] = si + sj;
        alive[static_cast<size_t>(j)] = 0;
        for (auto& l : lab)
            if (l == j) l = i;
        for (int c = 0; c < M; ++c) { Dm[static_cast<size_t>(j * M + c)] = inf; Dm[static_cast<size_t>(c * M + j)] = inf; }
        for (int c = 0; c < M; ++c)
        {
            const auto d = !alive[static_cast<size_t>(c)] || c == i ? inf : dist(c, i);
            Dm[static_cast<size_t>(i * M + c)] = d;
            Dm[static_cast<size_t>(c * M + i)] = d;
        }
    }
    return lab;
}

std::vector<int> groupTracklets(const Predictions& P, const std::vector<double>& on, double tau1, double tau2, double lam)
{
    auto tr = groupChain(P, on, tau1, lam);
    std::vector<int> idx, ids;
    for (size_t i = 0; i < tr.size(); ++i)
        if (tr[i] >= 0) { idx.push_back(static_cast<int>(i)); ids.push_back(tr[i]); }
    if (idx.empty()) return tr;
    std::vector<int> tids;
    const auto inv = uniqueInverse(ids, tids);
    const auto M = static_cast<int>(tids.size());
    if (M == 1) return tr;
    std::vector<double> size(static_cast<size_t>(M)), me(static_cast<size_t>(M * embedWidth)), mp(static_cast<size_t>(M * instrumentCount));
    for (size_t q = 0; q < idx.size(); ++q)
    {
        const auto i = static_cast<size_t>(idx[q]);
        const auto g = static_cast<size_t>(inv[q]);
        size[g] += 1;
        for (int c = 0; c < embedWidth; ++c) me[g * embedWidth + static_cast<size_t>(c)] += static_cast<double>(P.emb[i * embedWidth + static_cast<size_t>(c)]);
        const auto pn = normalisedRows(&P.probs[i * instrumentCount], 1, instrumentCount);
        for (int c = 0; c < instrumentCount; ++c) mp[g * instrumentCount + static_cast<size_t>(c)] += pn[static_cast<size_t>(c)];
    }
    for (int g = 0; g < M; ++g)
    {
        for (int c = 0; c < embedWidth; ++c) me[static_cast<size_t>(g * embedWidth + c)] /= size[static_cast<size_t>(g)];
        for (int c = 0; c < instrumentCount; ++c) mp[static_cast<size_t>(g * instrumentCount + c)] /= size[static_cast<size_t>(g)];
    }
    const auto lab = agglomerate({ { me, 1.0 }, { mp, lam } }, size, embedWidth, instrumentCount, tau2);
    std::vector<int> out(tr.size(), -1);
    for (size_t q = 0; q < idx.size(); ++q) out[static_cast<size_t>(idx[q])] = lab[static_cast<size_t>(inv[q])];
    return out;
}

std::array<double, 6> trackStats(const std::vector<double>& on, const std::vector<double>& off, const std::vector<double>& pitch)
{
    const auto n = pitch.size();
    double mean = 0, lo = inf, hi = -inf;
    for (const auto p : pitch) { const auto v = p / 64.0 - 1.0; mean += v; lo = std::min(lo, v); hi = std::max(hi, v); }
    mean /= static_cast<double>(n);
    double var = 0;
    for (const auto p : pitch) var += (p / 64.0 - 1.0 - mean) * (p / 64.0 - 1.0 - mean);
    double poly = 0;
    if (n <= 3000)
    {
        for (size_t i = 0; i < n; ++i)
        {
            int count = 0;
            for (size_t j = 0; j < n; ++j) count += std::min(off[i], off[j]) > std::max(on[i], on[j]) + 0.03;
            poly += count > 1.5;
        }
        poly /= static_cast<double>(n);
    }
    return { mean, std::sqrt(var / static_cast<double>(n)), lo, hi, std::log1p(static_cast<double>(n)) / 5.0, poly };
}

// decode.absorb_small
std::vector<int> absorbSmall(std::vector<int> inv, const std::vector<double>& emb, double frac, double tauA)
{
    const auto n = inv.size();
    if (n == 0 || frac <= 0 || tauA <= 0) return inv;
    const auto e = normalisedRows(emb.data(), n, embedWidth);
    while (true)
    {
        std::vector<int> tids;
        const auto lab = uniqueInverse(inv, tids);
        const auto M = tids.size();
        if (M < 2) break;
        std::vector<double> size(M), cen(M * embedWidth);
        for (size_t q = 0; q < n; ++q)
        {
            size[static_cast<size_t>(lab[q])] += 1;
            for (int c = 0; c < embedWidth; ++c) cen[static_cast<size_t>(lab[q]) * embedWidth + static_cast<size_t>(c)] += e[q * embedWidth + static_cast<size_t>(c)];
        }
        for (size_t g = 0; g < M; ++g)
            for (int c = 0; c < embedWidth; ++c) cen[g * embedWidth + static_cast<size_t>(c)] /= size[g];
        std::vector<size_t> bySize(M);
        std::iota(bySize.begin(), bySize.end(), 0);
        std::stable_sort(bySize.begin(), bySize.end(), [&](size_t a, size_t b) { return size[a] < size[b]; });
        auto done = true;
        for (const auto t : bySize)
        {
            const auto s = size[t] / static_cast<double>(n);
            if (s >= frac) break;
            std::vector<size_t> big;
            for (size_t g = 0; g < M; ++g)
                if (size[g] > size[t]) big.push_back(g);
            if (big.empty()) continue;
            auto worst = inf;
            for (const auto g : big)
            {
                double dot = 0;
                for (int c = 0; c < embedWidth; ++c) dot += cen[g * embedWidth + static_cast<size_t>(c)] * cen[t * embedWidth + static_cast<size_t>(c)];
                worst = std::min(worst, (1.0 - dot) - tauA * (1.0 - s / frac));
            }
            if (worst < 0)
            {
                std::vector<double> bigCen(big.size() * embedWidth);
                for (size_t b = 0; b < big.size(); ++b)
                    for (int c = 0; c < embedWidth; ++c) bigCen[b * embedWidth + static_cast<size_t>(c)] = cen[big[b] * embedWidth + static_cast<size_t>(c)];
                const auto cu = normalisedRows(bigCen.data(), big.size(), embedWidth);
                for (size_t q = 0; q < n; ++q)
                {
                    if (static_cast<size_t>(lab[q]) != t) continue;
                    size_t best = 0;
                    auto bestDot = -inf;
                    for (size_t b = 0; b < big.size(); ++b)
                    {
                        double dot = 0;
                        for (int c = 0; c < embedWidth; ++c) dot += e[q * embedWidth + static_cast<size_t>(c)] * cu[b * embedWidth + static_cast<size_t>(c)];
                        if (dot > bestDot) { bestDot = dot; best = b; }
                    }
                    inv[q] = tids[big[best]];
                }
                done = false;
                break;
            }
        }
        if (done) break;
    }
    return inv;
}

// decode.track_logits
std::vector<double> trackLogits(const std::vector<size_t>& ids, const Predictions& P, const NoteFeatures& f,
                                const std::vector<LinearLayer>& head, double alpha)
{
    std::vector<double> pn(instrumentCount);
    for (const auto i : ids)
        for (int c = 0; c < instrumentCount; ++c) pn[static_cast<size_t>(c)] += static_cast<double>(P.probs[i * instrumentCount + static_cast<size_t>(c)]);
    const auto total = std::accumulate(pn.begin(), pn.end(), 0.0);
    std::vector<double> ln(instrumentCount);
    for (int c = 0; c < instrumentCount; ++c) ln[static_cast<size_t>(c)] = std::log(std::max(pn[static_cast<size_t>(c)] / total, 1e-9));
    if (head.empty() || alpha <= 0) return ln;
    std::vector<double> x(noteStateWidth);
    for (const auto i : ids)
        for (int c = 0; c < noteStateWidth; ++c) x[static_cast<size_t>(c)] += static_cast<double>(P.state[i * noteStateWidth + static_cast<size_t>(c)]);
    for (auto& v : x) v /= static_cast<double>(ids.size());
    std::vector<double> on, off, pitch;
    for (const auto i : ids)
    {
        on.push_back(static_cast<double>(f.meta[i * 12]));
        off.push_back(std::max(static_cast<double>(f.meta[i * 12 + 1]), static_cast<double>(f.meta[i * 12]) + 0.02));
        pitch.push_back(std::nearbyint(static_cast<double>(f.meta[i * 12 + 2])));
    }
    for (const auto s : trackStats(on, off, pitch)) x.push_back(s);
    for (size_t li = 0; li < head.size(); ++li)
    {
        const auto& L = head[li];
        std::vector<double> y(static_cast<size_t>(L.out));
        for (int o = 0; o < L.out; ++o)
        {
            auto v = L.bias[static_cast<size_t>(o)];
            for (int c = 0; c < L.in; ++c) v += L.weights[static_cast<size_t>(o * L.in + c)] * x[static_cast<size_t>(c)];
            y[static_cast<size_t>(o)] = li + 1 < head.size() ? 0.5 * v * (1.0 + std::erf(v / std::sqrt(2.0))) : v;
        }
        x = y;
    }
    const auto top = *std::max_element(x.begin(), x.end());
    double z = 0;
    for (const auto v : x) z += std::exp(v - top);
    std::vector<double> out(instrumentCount);
    for (int c = 0; c < instrumentCount; ++c)
        out[static_cast<size_t>(c)] = alpha * (x[static_cast<size_t>(c)] - top - std::log(z)) + (1 - alpha) * ln[static_cast<size_t>(c)];
    return out;
}
}

const Instrument& instrument(int index)
{
    static const auto all = []
    {
        std::vector<Instrument> v;
        for (const auto& e : table) v.push_back({ e.name, e.program });
        return v;
    }();
    return all[static_cast<size_t>(index)];
}

NoteFeatures noteFeatures(const std::vector<Note>& notes, const Maps& maps, const States& H, const States& S, const Thresholds& th)
{
    // assign_slots: the voice of the nearest same-pitch transcriber note within 0.1 s.
    const auto own = decodeNotes(maps, th);
    struct In { double on, off, pitch, slot; };
    std::vector<In> in;
    for (const auto& n : notes) in.push_back({ n.onset, std::max(n.offset, n.onset + 0.03), static_cast<double>(n.pitch), 0.0 }); // MIN_END_S
    for (auto& x : in)
    {
        auto best = inf;
        int bestSlot = 0;
        for (const auto& o : own)
            if (o.pitch == static_cast<int>(x.pitch) && std::abs(x.on - o.onset) < best) { best = std::abs(x.on - o.onset); bestSlot = o.slot - 1; }
        x.slot = best <= 0.1 ? bestSlot : 0.0;
    }
    std::stable_sort(in.begin(), in.end(), [](const In& a, const In& b) { return std::tie(a.on, a.pitch) < std::tie(b.on, b.pitch); });
    for (auto& x : in) x.off = std::max(x.off, x.on + 0.02);

    // gather
    const auto T = maps.frames;
    NoteFeatures f;
    f.meta.resize(in.size() * 12);
    f.taps.resize(in.size() * 3 * stateWidth);
    std::vector<std::vector<float>> prefix(6);
    for (const int h : { 1, 4 })
    {
        auto& p = prefix[static_cast<size_t>(h)];
        p.assign(static_cast<size_t>(T + 1) * keyCount, 0.0f);
        std::vector<double> running(keyCount);
        for (int t = 0; t < T; ++t)
            for (int l = 0; l < keyCount; ++l)
                p[static_cast<size_t>((t + 1) * keyCount + l)] = static_cast<float>(running[static_cast<size_t>(l)] += maps.head(h)[t * keyCount + l]);
    }
    for (size_t i = 0; i < in.size(); ++i)
    {
        const auto& x = in[i];
        const auto lane = std::clamp(static_cast<int>(std::nearbyint(x.pitch)) - 21, 0, keyCount - 1);
        const auto t0 = std::clamp(static_cast<int>(std::nearbyint(x.on / frameSeconds)), 0, T - 1);
        const auto te = std::min(std::max(static_cast<int>(std::ceil(x.off / frameSeconds)), t0 + 1), T);
        const auto at = [&](int h, int t) { return maps.head(h)[std::clamp(t, 0, T - 1) * keyCount + lane]; };
        const auto mx3 = [&](int h, int t) { return std::max({ at(h, t - 1), at(h, t), at(h, t + 1) }); };
        const auto spanMean = [&](int h)
        {
            const auto& p = prefix[static_cast<size_t>(h)];
            return (p[static_cast<size_t>(te * keyCount + lane)] - p[static_cast<size_t>(t0 * keyCount + lane)]) / static_cast<float>(std::max(te - t0, 1));
        };
        auto* m = &f.meta[i * 12];
        m[0] = static_cast<float>(x.on); m[1] = static_cast<float>(x.off); m[2] = static_cast<float>(x.pitch); m[3] = static_cast<float>(x.slot);
        m[4] = mx3(0, t0); m[5] = mx3(3, t0); m[6] = at(1, t0); m[7] = at(4, t0);
        m[8] = spanMean(1); m[9] = spanMean(4); m[10] = mx3(2, te - 1); m[11] = mx3(5, te - 1);
        float rows[3][stateWidth] {};
        const auto* h0 = H.at(t0, lane);
        for (int c = 0; c < stateWidth; ++c) rows[0][c] = static_cast<float>(h0[c]);
        const auto span = [&](const States& M, int cap, float* acc)
        {
            float count = 0;
            const auto lim = std::min(te, t0 + cap);
            for (int k = 0; k < cap; ++k)
            {
                const auto t = t0 + k;
                const auto use = t < lim ? 1.0f : 0.0f;
                const auto* r = M.at(std::min(t, T - 1), lane);
                for (int c = 0; c < stateWidth; ++c) acc[c] += static_cast<float>(r[c]) * use;
                count += use;
            }
            for (int c = 0; c < stateWidth; ++c) acc[c] /= std::max(count, 1.0f);
        };
        span(H, 50, rows[1]);
        span(S, 10, rows[2]);
        for (int r = 0; r < 3; ++r)
        {
            float top = 0;
            for (int c = 0; c < stateWidth; ++c) top = std::max(top, std::abs(rows[r][c]));
            const auto sc = std::max(top, 1e-6f) / 127.0f;
            const auto scale = static_cast<float>(static_cast<_Float16>(sc));
            for (int c = 0; c < stateWidth; ++c)
            {
                const auto q = std::clamp(std::nearbyint(rows[r][c] / sc), -127.0f, 127.0f);
                f.taps[(i * 3 + static_cast<size_t>(r)) * stateWidth + static_cast<size_t>(c)] = static_cast<_Float16>(q * scale);
            }
        }
    }
    return f;
}

std::vector<GroupWindow> groupWindows(const NoteFeatures& f, const std::vector<float>& audio)
{
    std::vector<GroupWindow> out;
    const auto n = f.count();
    if (n == 0) return out;
    std::vector<double> on(n);
    for (size_t i = 0; i < n; ++i) on[i] = static_cast<double>(f.meta[i * 12]);
    const auto lower = [&](double t) { return static_cast<size_t>(std::lower_bound(on.begin(), on.end(), t) - on.begin()); };
    std::vector<int16_t> pcm(audio.size());
    for (size_t i = 0; i < audio.size(); ++i) pcm[i] = static_cast<int16_t>(std::clamp(std::nearbyint(audio[i] * 32768.0f), -32768.0f, 32767.0f));
    const auto end = on.back();
    double t0 = 0;
    while (true)
    {
        const auto a = lower(t0), b = lower(t0 + groupWindow);
        std::vector<int> sel;
        for (auto i = a; i < std::min(b, a + maxGroupNotes); ++i) sel.push_back(static_cast<int>(i));
        if (!sel.empty())
        {
            GroupWindow w;
            w.start = t0;
            w.notes = sel;
            out.push_back(std::move(w));
        }
        if (b >= n && a + maxGroupNotes >= b) break;
        if (b - a > static_cast<size_t>(maxGroupNotes)) t0 = std::max(t0 + 0.25 * groupHop, on[a + maxGroupNotes / 2]);
        else t0 += groupHop;
        if (t0 > end) break;
    }
    for (auto& w : out)
    {
        auto sel = w.notes;
        while (sel.size() < 4) sel.push_back(w.notes[sel.size() % w.notes.size()]); // fewer than 4 notes: the inputs repeat them
        for (const auto i : sel)
        {
            for (int c = 0; c < 12; ++c) w.meta.push_back(f.meta[static_cast<size_t>(i) * 12 + static_cast<size_t>(c)]);
            w.taps.insert(w.taps.end(), f.taps.begin() + static_cast<std::ptrdiff_t>(i) * 3 * stateWidth,
                          f.taps.begin() + static_cast<std::ptrdiff_t>(i + 1) * 3 * stateWidth);
        }
        for (size_t q = 0; q < sel.size(); ++q)
        {
            w.meta[q * 12] -= static_cast<float>(w.start);
            w.meta[q * 12 + 1] = std::min(w.meta[q * 12 + 1] - static_cast<float>(w.start), static_cast<float>(groupWindow + groupPadAfter));
        }
        w.audio.assign(groupWindowSamples, 0.0f);
        const auto s0 = static_cast<long long>(std::nearbyint((w.start - groupPadBefore) * sampleRate));
        for (long long k = std::max(0LL, s0); k < std::min<long long>(s0 + groupWindowSamples, static_cast<long long>(pcm.size())); ++k)
            w.audio[static_cast<size_t>(k - s0)] = static_cast<float>(pcm[static_cast<size_t>(k)]) / 32768.0f;
    }
    return out;
}

std::vector<Track> groupTracks(const NoteFeatures& f, const std::vector<GroupWindow>& windows, const std::vector<GroupOutput>& outputs,
                               const std::vector<LinearLayer>& head, double ratio, int smallestTrack)
{
    constexpr double tau = 0.1, tau2 = 0.4, lam = 0.5, alpha = 0.5, absorb = 0.3, absorbFrac = 0.25;
    constexpr int refine = 2;
    const auto minNotes = std::max(1, smallestTrack);
    const auto n = f.count();
    if (n == 0) return {};
    // Grouper.predict: window predictions averaged, weighted towards the window centre.
    Predictions P;
    std::vector<double> acc(n * instrumentCount), wsum(n), best(n, -1.0), eacc(n * embedWidth);
    P.state.assign(n * noteStateWidth, static_cast<_Float16>(0.0f));
    for (size_t w = 0; w < windows.size(); ++w)
    {
        const auto& win = windows[w];
        const auto& o = outputs[w];
        Predictions::Window pw;
        pw.start = win.start;
        const auto m = win.notes.size();
        for (size_t q = 0; q < m; ++q)
        {
            const auto i = static_cast<size_t>(win.notes[q]);
            const auto* logits = &o.logits[q * instrumentCount];
            const auto top = *std::max_element(logits, logits + instrumentCount);
            float sum = 0;
            std::array<float, instrumentCount> p {};
            for (int c = 0; c < instrumentCount; ++c) sum += p[static_cast<size_t>(c)] = std::exp(logits[c] - top);
            for (auto& v : p) v /= sum;
            const auto wt = std::clamp(1.0 - std::abs((static_cast<double>(f.meta[i * 12]) - win.start) / groupWindow - 0.5) * 2.0, 0.05, 1.0);
            for (int c = 0; c < instrumentCount; ++c) acc[i * instrumentCount + static_cast<size_t>(c)] += static_cast<double>(p[static_cast<size_t>(c)]) * wt;
            wsum[i] += wt;
            for (int c = 0; c < embedWidth; ++c) eacc[i * embedWidth + static_cast<size_t>(c)] += static_cast<double>(o.embedding[q * embedWidth + static_cast<size_t>(c)]) * wt;
            if (wt > best[i])
            {
                best[i] = wt;
                for (int c = 0; c < noteStateWidth; ++c) P.state[i * noteStateWidth + static_cast<size_t>(c)] = static_cast<_Float16>(o.state[q * noteStateWidth + static_cast<size_t>(c)]);
            }
            pw.notes.push_back(static_cast<int>(i));
            for (int c = 0; c < embedWidth; ++c) pw.emb.push_back(static_cast<_Float16>(o.embedding[q * embedWidth + static_cast<size_t>(c)]));
            for (int c = 0; c < instrumentCount; ++c) pw.probs.push_back(static_cast<_Float16>(p[static_cast<size_t>(c)]));
        }
        P.windows.push_back(std::move(pw));
    }
    P.probs.resize(n * instrumentCount);
    P.emb.resize(n * embedWidth);
    for (size_t i = 0; i < n; ++i)
    {
        const auto ws = std::max(wsum[i], 1e-9);
        for (int c = 0; c < instrumentCount; ++c) P.probs[i * instrumentCount + static_cast<size_t>(c)] = static_cast<float>(acc[i * instrumentCount + static_cast<size_t>(c)] / ws);
        double norm = 0;
        for (int c = 0; c < embedWidth; ++c) norm += eacc[i * embedWidth + static_cast<size_t>(c)] * eacc[i * embedWidth + static_cast<size_t>(c)];
        norm = std::max(std::sqrt(norm), 1e-9);
        for (int c = 0; c < embedWidth; ++c) P.emb[i * embedWidth + static_cast<size_t>(c)] = static_cast<float>(eacc[i * embedWidth + static_cast<size_t>(c)] / norm);
    }

    // decode.decode
    std::vector<double> on(n);
    for (size_t i = 0; i < n; ++i) on[i] = static_cast<double>(f.meta[i * 12]);
    const auto track = groupTracklets(P, on, tau, tau2, lam);
    std::vector<int> idx, ids;
    for (size_t i = 0; i < n; ++i)
        if (track[i] >= 0) { idx.push_back(static_cast<int>(i)); ids.push_back(track[i]); }
    if (idx.empty()) return {};
    std::vector<int> tids;
    auto inv = uniqueInverse(ids, tids);
    const auto T = tids.size();
    const auto bincount = [&] { std::vector<int> s(T); for (const auto v : inv) ++s[static_cast<size_t>(v)]; return s; };
    auto size = bincount();
    std::vector<double> emb(idx.size() * embedWidth);
    for (size_t q = 0; q < idx.size(); ++q)
        for (int c = 0; c < embedWidth; ++c) emb[q * embedWidth + static_cast<size_t>(c)] = static_cast<double>(P.emb[static_cast<size_t>(idx[q]) * embedWidth + static_cast<size_t>(c)]);
    std::vector<double> probs(idx.size() * instrumentCount);
    for (size_t q = 0; q < idx.size(); ++q)
        for (int c = 0; c < instrumentCount; ++c) probs[q * instrumentCount + static_cast<size_t>(c)] = static_cast<double>(P.probs[static_cast<size_t>(idx[q]) * instrumentCount + static_cast<size_t>(c)]);
    const auto pnAll = normalisedRows(probs.data(), idx.size(), instrumentCount);
    for (int pass = 0; pass < refine; ++pass)
    {
        std::vector<size_t> keep;
        for (size_t t = 0; t < T; ++t)
            if (size[t] >= minNotes) keep.push_back(t);
        if (keep.size() < 2) break;
        std::vector<double> cen(T * embedWidth), pm(T * instrumentCount);
        for (size_t q = 0; q < idx.size(); ++q)
        {
            const auto t = static_cast<size_t>(inv[q]);
            for (int c = 0; c < embedWidth; ++c) cen[t * embedWidth + static_cast<size_t>(c)] += emb[q * embedWidth + static_cast<size_t>(c)];
            for (int c = 0; c < instrumentCount; ++c) pm[t * instrumentCount + static_cast<size_t>(c)] += probs[q * instrumentCount + static_cast<size_t>(c)];
        }
        std::vector<double> ck, pk;
        for (const auto t : keep)
        {
            ck.insert(ck.end(), cen.begin() + static_cast<std::ptrdiff_t>(t * embedWidth), cen.begin() + static_cast<std::ptrdiff_t>((t + 1) * embedWidth));
            pk.insert(pk.end(), pm.begin() + static_cast<std::ptrdiff_t>(t * instrumentCount), pm.begin() + static_cast<std::ptrdiff_t>((t + 1) * instrumentCount));
        }
        const auto cn = normalisedRows(ck.data(), keep.size(), embedWidth), pmn = normalisedRows(pk.data(), keep.size(), instrumentCount);
        for (size_t q = 0; q < idx.size(); ++q)
        {
            size_t bestK = 0;
            auto bestScore = -inf;
            for (size_t k = 0; k < keep.size(); ++k)
            {
                double s = 0, sp = 0;
                for (int c = 0; c < embedWidth; ++c) s += emb[q * embedWidth + static_cast<size_t>(c)] * cn[k * embedWidth + static_cast<size_t>(c)];
                for (int c = 0; c < instrumentCount; ++c) sp += pnAll[q * instrumentCount + static_cast<size_t>(c)] * pmn[k * instrumentCount + static_cast<size_t>(c)];
                s += lam * sp;
                if (s > bestScore) { bestScore = s; bestK = k; }
            }
            inv[q] = static_cast<int>(keep[bestK]);
        }
        size = bincount();
    }
    std::vector<double> mass(T * instrumentCount);
    for (size_t q = 0; q < idx.size(); ++q)
        for (int c = 0; c < instrumentCount; ++c)
            mass[static_cast<size_t>(inv[q]) * instrumentCount + static_cast<size_t>(c)] += static_cast<double>(P.probs[static_cast<size_t>(idx[q]) * instrumentCount + static_cast<size_t>(c)]);
    std::vector<size_t> big;
    for (size_t t = 0; t < T; ++t)
        if (size[t] >= minNotes) big.push_back(t);
    if (big.empty()) big.push_back(static_cast<size_t>(std::max_element(size.begin(), size.end()) - size.begin()));
    std::vector<uint8_t> isBig(T);
    for (const auto t : big) isBig[t] = 1;
    std::vector<double> bigMass;
    for (const auto t : big) bigMass.insert(bigMass.end(), mass.begin() + static_cast<std::ptrdiff_t>(t * instrumentCount), mass.begin() + static_cast<std::ptrdiff_t>((t + 1) * instrumentCount));
    const auto bign = normalisedRows(bigMass.data(), big.size(), instrumentCount), src = normalisedRows(mass.data(), T, instrumentCount);
    for (size_t t = 0; t < T; ++t)
    {
        if (isBig[t] || size[t] == 0) continue;
        size_t bestB = 0;
        auto bestDot = -inf;
        for (size_t b = 0; b < big.size(); ++b)
        {
            double dot = 0;
            for (int c = 0; c < instrumentCount; ++c) dot += bign[b * instrumentCount + static_cast<size_t>(c)] * src[t * instrumentCount + static_cast<size_t>(c)];
            if (dot > bestDot) { bestDot = dot; bestB = b; }
        }
        for (auto& v : inv)
            if (v == static_cast<int>(t)) v = static_cast<int>(big[bestB]);
    }
    inv = absorbSmall(inv, emb, absorbFrac, absorb);
    std::vector<int> finalIds;
    uniqueInverse(inv, finalIds);
    std::vector<std::pair<int, std::vector<size_t>>> groups;
    const auto& C = credit();
    for (const auto t : finalIds)
    {
        std::vector<size_t> members;
        for (size_t q = 0; q < idx.size(); ++q)
            if (inv[q] == t) members.push_back(static_cast<size_t>(idx[q]));
        const auto z = trackLogits(members, P, f, head, alpha);
        const auto top = *std::max_element(z.begin(), z.end());
        std::vector<double> q(instrumentCount);
        double sum = 0;
        for (int c = 0; c < instrumentCount; ++c) sum += q[static_cast<size_t>(c)] = std::exp(z[static_cast<size_t>(c)] - top);
        int k = 0;
        auto bestCredit = -inf;
        for (int a = 0; a < instrumentCount; ++a)
        {
            double v = 0;
            for (int b = 0; b < instrumentCount; ++b) v += C[static_cast<size_t>(a * instrumentCount + b)] * (q[static_cast<size_t>(b)] / sum);
            if (v > bestCredit) { bestCredit = v; k = a; }
        }
        const auto found = std::find_if(groups.begin(), groups.end(), [k](const auto& g) { return g.first == k; });
        if (found != groups.end()) found->second.insert(found->second.end(), members.begin(), members.end());
        else groups.push_back({ k, members });
    }
    // Grouper._tracks: the largest first; same-pitch notes within 30 ms of the last kept one are one note.
    std::stable_sort(groups.begin(), groups.end(), [](const auto& a, const auto& b) { return a.second.size() > b.second.size(); });
    std::vector<Track> tracks;
    for (auto& [instrumentIndex, ids] : groups)
    {
        std::sort(ids.begin(), ids.end());
        const auto onOf = [&](size_t i) { return static_cast<double>(f.meta[i * 12]) * ratio; };
        const auto pitchOf = [&](size_t i) { return static_cast<int>(std::nearbyint(f.meta[i * 12 + 2])); };
        auto order = ids;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return std::pair(pitchOf(a), onOf(a)) < std::pair(pitchOf(b), onOf(b)); });
        std::vector<size_t> keep;
        for (const auto i : order)
        {
            if (!keep.empty() && pitchOf(i) == pitchOf(keep.back()) && onOf(i) - onOf(keep.back()) <= 0.03) continue;
            keep.push_back(i);
        }
        std::stable_sort(keep.begin(), keep.end(), [&](size_t a, size_t b) { return onOf(a) < onOf(b); });
        Track track { instrumentIndex, {} };
        for (const auto i : keep)
        {
            const auto on = onOf(i), off = static_cast<double>(f.meta[i * 12 + 1]) * ratio;
            const auto conf = f.meta[i * 12 + 3] > 0.5f ? f.meta[i * 12 + 5] : f.meta[i * 12 + 4];
            track.notes.push_back({ on, std::max(off, on + 0.02), pitchOf(i),
                                    static_cast<int>(std::clamp(20.0f + 107.0f * conf, 1.0f, 127.0f)) });
        }
        tracks.push_back(std::move(track));
    }
    return tracks;
}
}
