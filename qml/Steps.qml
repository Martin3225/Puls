import QtQuick

// Where the keys lead in a list of songs or covers. What is marked is remembered by the list itself.
QtObject {
    id: root

    property list<int> parts // how many there are in every part of the page, each of them begins on a new line
    property int columns: 1
    property int page: 1 // so many lines can be seen at once
    readonly property int count: parts.reduce((sum, length) => sum + length, 0)

    // The row that the key leads to from `row`, -1 standing for none, or null when it means something
    // else. `start` is where one begins; in a text some of the keys belong to the cursor.
    function follow(key: int, row: int, start: int, typing: bool): var {
        if (count === 0)
            return null;
        const none = row < 0;
        switch (key) {
        case Qt.Key_Down:
            return none ? start : below(row);
        case Qt.Key_Up:
            return none ? -1 : above(row);
        case Qt.Key_Tab:
            return none ? start : Math.min(count - 1, row + 1);
        case Qt.Key_Backtab:
            return Math.max(-1, row - 1);
        case Qt.Key_Right:
            return none || columns === 1 ? null : Math.min(count - 1, row + 1);
        case Qt.Key_Left:
            return none || columns === 1 ? null : Math.max(0, row - 1);
        case Qt.Key_PageDown:
            if (none)
                return start;
            for (let i = 0; i < page; ++i)
                row = below(row);
            return row;
        case Qt.Key_PageUp:
            for (let i = 0; i < page && above(row) >= 0; ++i)
                row = above(row);
            return row;
        case Qt.Key_Home:
            return none && typing ? null : 0;
        case Qt.Key_End:
            return none && typing ? null : count - 1;
        }
        return null;
    }
    // One line down; the last one stays where it is.
    function below(row: int): int {
        let first = 0;
        for (let i = 0; i < parts.length; ++i) {
            const end = first + parts[i];
            if (row < end) {
                const column = (row - first) % columns;
                const line = row - column + columns;
                if (line < end)
                    return Math.min(line + column, end - 1);
                const next = parts.slice(i + 1).find(length => length > 0) ?? 0;
                return next > 0 ? end + Math.min(column, next - 1) : row;
            }
            first = end;
        }
        return row;
    }
    // One line up, -1 above the first one.
    function above(row: int): int {
        let first = 0;
        let before = 0; // the length of the part before this one
        for (const length of parts) {
            if (row < first + length) {
                if (row - columns >= first)
                    return row - columns;
                const line = before - 1 - (before - 1) % columns;
                return before > 0 ? first - before + Math.min(line + (row - first) % columns, before - 1) : -1;
            }
            before = length || before;
            first += length;
        }
        return -1;
    }
}
