import QtQuick
import QtTest
import VisionInspector

// What the tests of the whole window share: finding and pressing its parts, and telling whether a person can see them.
TestCase {
    id: root

    // The window of the program that runs now.
    required property Main window

    // Wait for something that a job of the program does. A busy computer may take long for it.
    function waitFor(condition) {
        tryVerify(condition, 30000);
    }

    // Find the visible items with a name.
    function findAll(name) {
        // The items only move to their places when the next picture is drawn.
        waitForPolish(window);
        return setup.FindItems(window.contentItem, name);
    }

    function find(name) {
        const items = findAll(name);
        compare(items.length, 1, name);
        return items[0];
    }

    function click(name) {
        mouseClick(find(name));
    }

    function shows(text) {
        return setup.GetTexts(window.contentItem).includes(text);
    }

    // Let the program get the keys, which go to the window that has the test in it. The `cleanup` of the test has to set `parent` back before that window is gone.
    function typeInWindow() {
        parent = window.contentItem;
        window.requestActivate();
        tryVerify(() => window.active);
    }

    function isLoading(item) {
        return item.status === Image.Loading || Array.from(item.children).some(isLoading);
    }

    // Tell whether nothing in front of a button, in whatever part of the window, and no edge of the window hides the button.
    function isInSight(button) {
        return isInFront(button, 1, 1) && isInFront(button, button.width - 1, button.height - 1);
    }

    // Tell whether an item is what a person sees at one of its points. At each step the front item there is either around the item or hides it.
    function isInFront(item, x, y) {
        let front = window.contentItem;
        while (front && front !== item) {
            const point = item.mapToItem(front, x, y);
            front = front.childAt(point.x, point.y);
        }
        return front === item;
    }

    // Every button is in sight, at least as wide as its text, and gets what the mouse presses.
    function checkButtons(names) {
        for (const name of names) {
            const button = find(name);
            verify(isInSight(button), `${name} is in sight`);
            verify(button.width >= button.implicitWidth, `${name} shows its text`);
            if (!button.enabled)
                continue;

            // The mouse leaves the button before it is released, so that the button does nothing.
            mousePress(button);
            verify(button.pressed, `${name} can be pressed`);
            mouseMove(button, button.width / 2, -20);
            mouseRelease(button, button.width / 2, -20);
        }
    }
}
