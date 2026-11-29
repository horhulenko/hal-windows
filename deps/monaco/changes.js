// Change markers of the editor: which lines differ from the saved text.
// Kept apart from host.js so that it can be tested without the editor (it also loads as a module in Node).
(function (root) {
    'use strict';

    // Texts that differ in more places than this are not compared in detail, the whole differing part counts as changed.
    var MAX_DIFFERENCES = 1500;

    /**
     * Compares two texts line by line (Myers' algorithm, fast when the texts differ in few places).
     *
     * @param {string[]} a - The lines of the saved text.
     * @param {string[]} b - The lines of the current text.
     * @returns {{aStart:number, aCount:number, bStart:number, bCount:number}[]} The places where the texts differ
     *   (indices from 0): aCount lines of a from aStart on were replaced by bCount lines of b from bStart on.
     */
    function diffLines(a, b) {
        var start = 0;
        while (start < a.length && start < b.length && a[start] === b[start]) start++;
        var endA = a.length, endB = b.length;
        while (endA > start && endB > start && a[endA - 1] === b[endB - 1]) { endA--; endB--; }

        var n = endA - start, m = endB - start;
        if (n === 0 && m === 0) return [];
        var whole = [{ aStart: start, aCount: n, bStart: start, bCount: m }];
        // only added or only removed lines: nothing to compare
        if (n === 0 || m === 0) return whole;

        // v[k] is the furthest line of a reached on diagonal k (k = line of a - line of b) with d differences
        var limit = Math.min(MAX_DIFFERENCES, n + m);
        var offset = limit + 1;
        var v = new Int32Array(2 * limit + 3);
        var trace = [];
        var found = -1;
        var d, k, x, y;
        for (d = 0; d <= limit && found < 0; d++) {
            trace.push(v.slice());
            for (k = -d; k <= d; k += 2) {
                if (k === -d || (k !== d && v[offset + k - 1] < v[offset + k + 1])) x = v[offset + k + 1];
                else x = v[offset + k - 1] + 1;
                y = x - k;
                while (x < n && y < m && a[start + x] === b[start + y]) { x++; y++; }
                v[offset + k] = x;
                if (x >= n && y >= m) { found = d; break; }
            }
        }
        if (found < 0) return whole;

        // walk back through the states to find out which lines were removed from a and which were added in b
        var removed = new Uint8Array(n), added = new Uint8Array(m);
        x = n; y = m;
        for (d = found; d > 0; d--) {
            var state = trace[d];
            k = x - y;
            var previousK = (k === -d || (k !== d && state[offset + k - 1] < state[offset + k + 1])) ? k + 1 : k - 1;
            var previousX = state[offset + previousK];
            var previousY = previousX - previousK;
            while (x > previousX && y > previousY) { x--; y--; }
            if (x === previousX) added[previousY] = 1;
            else removed[previousX] = 1;
            x = previousX; y = previousY;
        }

        var hunks = [];
        var current = null;
        var i = 0, j = 0;
        while (i < n || j < m) {
            if (i < n && removed[i]) {
                if (!current) { current = { aStart: start + i, aCount: 0, bStart: start + j, bCount: 0 }; hunks.push(current); }
                current.aCount++; i++;
            } else if (j < m && added[j]) {
                if (!current) { current = { aStart: start + i, aCount: 0, bStart: start + j, bCount: 0 }; hunks.push(current); }
                current.bCount++; j++;
            } else {
                current = null;
                i++; j++;
            }
        }
        return hunks;
    }

    /**
     * Turns the differences into markers for the lines of the current text.
     *
     * @param {string[]} a - The lines of the saved text.
     * @param {string[]} b - The lines of the current text.
     * @returns {{line:number, type:string, original:string[]}[]} One marker per affected line (lines from 1).
     *   type is "added", "modified", "deleted-below" (lines were removed after this line) or "deleted-above"
     *   (lines were removed before the first line). original holds the saved lines the marker stands for.
     */
    function changeMarkers(a, b) {
        var markers = [];
        diffLines(a, b).forEach(function (hunk) {
            var common = Math.min(hunk.aCount, hunk.bCount);
            var k;
            for (k = 0; k < common; k++) {
                markers.push({ line: hunk.bStart + k + 1, type: 'modified', original: [a[hunk.aStart + k]] });
            }
            for (k = common; k < hunk.bCount; k++) {
                markers.push({ line: hunk.bStart + k + 1, type: 'added', original: [] });
            }
            if (hunk.aCount > common) {
                var removed = a.slice(hunk.aStart + common, hunk.aStart + hunk.aCount);
                var before = hunk.bStart + common;    // number of current lines in front of the gap
                if (before === 0) {
                    markers.push({ line: 1, type: 'deleted-above', original: removed });
                } else {
                    markers.push({ line: before, type: 'deleted-below', original: removed });
                }
            }
        });
        return markers;
    }

    var api = { diffLines: diffLines, changeMarkers: changeMarkers };
    if (typeof module !== 'undefined' && module.exports) module.exports = api;
    else root.halChanges = api;
})(typeof window !== 'undefined' ? window : this);
