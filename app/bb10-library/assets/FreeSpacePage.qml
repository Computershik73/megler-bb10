// Free Up Space (the W10M shell's ui/FreeSpaceScreen): what Megler can remove to make room, each thing with its size and a
// check box, and the caches of the apps. Nothing goes until it is chosen and confirmed (src/FreeSpace.cpp).
import bb.cascades 1.3
import bb.system 1.2

Page {
    id: page
    property variant nav
    property variant kept: ({})
    property bool working: false
    property bool filling: false

    titleBar: TitleBar {
        title: megler.t("free.title")
    }

    function titleOf(t) {
        if (t.kind == "cache") return t.title || t.package;
        if (t.kind == "leftData") return megler.tf("free.leftData", { "app": t.package });
        return megler.t("free." + t.kind);
    }

    function detailOf(t) {
        if (t.kind == "cache") return "";
        if (t.kind == "packages") return megler.tf("bb10.free.packages.detail", { "names": t.names });
        return megler.t("free." + t.kind + ".detail");
    }

    function look() {
        busy.say(megler.t("free.looking"));
        megler.freeSpaceLook();
    }

    // What the user had chosen stays chosen when the page looks again.
    function found(things, unmeasured, listed) {
        var had = kept, i, r, n = 0, cached = 0, cachedBytes = 0;
        filling = true;
        files.removeAll();
        caches.removeAll();
        for (i = 0; i < things.length; i++) {
            r = rowDef.createObject();
            r.key = things[i].key;
            r.bytes = things[i].bytes;
            r.name = titleOf(things[i]);
            r.text = r.name + "  (" + megler.inWords(things[i].bytes) + ")";
            r.detail = detailOf(things[i]);
            r.checked = had[r.key] != undefined ? had[r.key] : things[i].chosen;
            if (things[i].kind == "cache") {
                caches.add(r);
                cached++;
                cachedBytes += things[i].bytes;
            } else {
                files.add(r);
                n++;
            }
        }
        nothing.visible = n == 0;
        unlisted.visible = !listed;
        noCaches.visible = cached == 0;
        allCaches.visible = cached > 1;
        allCaches.text = megler.t("free.caches.all") + "  (" + megler.inWords(cachedBytes) + ")";
        cachesFooter.text = megler.t("free.caches.footer") + (unmeasured > 0 ? " " + megler.tn("free.unmeasured", unmeasured, {}) : "");
        filling = false;
        busy.visible = false;
        lists.visible = true;
        changed();
    }

    function rows() {
        var out = [], i;
        for (i = 0; i < files.count(); i++) out.push(files.at(i));
        for (i = 0; i < caches.count(); i++) out.push(caches.at(i));
        return out;
    }

    function changed() {
        var all = rows(), k = {}, n = 0, every = true, i;
        if (filling) return;
        for (i = 0; i < all.length; i++) {
            k[all[i].key] = all[i].checked;
            if (all[i].checked) n += all[i].bytes;
            if (all[i].key.indexOf("cache:") == 0 && !all[i].checked) every = false;
        }
        kept = k;
        go.enabled = n > 0 && !working;
        go.text = n > 0 ? megler.tf("free.button", { "size": megler.inWords(n) }) : megler.t("free.choose");
        filling = true;
        allCaches.checked = every;
        filling = false;
    }

    function confirm() {
        var all = rows(), what = "", n = 0, c = 0, cb = 0, i;
        for (i = 0; i < all.length; i++) {
            if (!all[i].checked) continue;
            n += all[i].bytes;
            if (all[i].key.indexOf("cache:") == 0) {
                c++;
                cb += all[i].bytes;
            } else what += "\n\u2022 " + all[i].name + " \u2014 " + megler.inWords(all[i].bytes);
        }
        if (c) what += "\n\u2022 " + megler.tn("free.confirm.caches", c, {}) + " \u2014 " + megler.inWords(cb);
        ask.title = megler.tf("free.confirm.title", { "size": megler.inWords(n) });
        ask.body = megler.t("free.confirm.message") + what;
        ask.show();
    }

    function remove() {
        var all = rows(), keys = [], i;
        for (i = 0; i < all.length; i++) if (all[i].checked) keys.push(all[i].key);
        if (!keys.length) return;
        working = true;
        lists.visible = false;
        result.visible = false;
        busy.say(megler.t("free.working"));
        megler.freeSpaceRemove(keys);
    }

    function done(freed, failed, later) {
        result.text = megler.tf("free.done", { "size": freed }) + (failed > 0 ? " " + megler.tn("free.failed", failed, {}) : "")
            + (later ? " " + megler.tf("free.later", { "apps": later }) : "");
        result.visible = true;
        working = false;
        look();
    }

    function at(pkg) { busy.say(megler.tf("free.clearing", { "app": megler.app(pkg).label || pkg })); }

    ScrollView {
        Container {
            leftPadding: 30
            rightPadding: 30
            topPadding: 10
            bottomPadding: 40

            Label { text: megler.t("free.intro"); multiline: true; textStyle.base: SystemDefaults.TextStyles.SubtitleText }
            Label { id: result; visible: false; multiline: true }
            Container {
                id: busy
                visible: false
                function say(what) {
                    now.text = what;
                    visible = true;
                }
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                ActivityIndicator { running: busy.visible; preferredWidth: 60; preferredHeight: 60 }
                Label { id: now; multiline: true; verticalAlignment: VerticalAlignment.Center }
            }
            Container {
                id: lists
                visible: false
                Header { title: megler.t("free.files") }
                Container { id: files }
                Label { id: nothing; visible: false; text: megler.t("free.nothing") + ". " + megler.t("free.nothing.detail"); multiline: true }
                Label { id: unlisted; visible: false; text: megler.t("free.unlisted"); multiline: true; textStyle.base: SystemDefaults.TextStyles.SubtitleText }
                Header { title: megler.t("free.caches") }
                Label { id: noCaches; visible: false; text: megler.t("free.caches.none") }
                CheckBox {
                    id: allCaches
                    visible: false
                    onCheckedChanged: {
                        if (page.filling) return;
                        page.filling = true;
                        for (var i = 0; i < caches.count(); i++) caches.at(i).checked = checked;
                        page.filling = false;
                        page.changed();
                    }
                }
                Container { id: caches }
                Label { id: cachesFooter; multiline: true; textStyle.base: SystemDefaults.TextStyles.SubtitleText }
                Button {
                    id: go
                    enabled: false
                    horizontalAlignment: HorizontalAlignment.Fill
                    onClicked: page.confirm()
                }
            }
        }
    }

    attachedObjects: [
        ComponentDefinition {
            id: rowDef
            Container {
                property string key
                property string name
                property real bytes
                property alias text: box.text
                property alias checked: box.checked
                property alias detail: more.text
                topPadding: 6
                bottomPadding: 6
                CheckBox { id: box; onCheckedChanged: page.changed() }
                Label { id: more; visible: text != ""; multiline: true; textStyle.base: SystemDefaults.TextStyles.SubtitleText }
            }
        },
        SystemDialog {
            id: ask
            confirmButton.label: megler.t("free.confirm.button")
            cancelButton.label: megler.t("common.cancel")
            defaultButton: cancelButton
            onFinished: if (value == SystemUiResult.ConfirmButtonSelection) page.remove()
        }
    ]

    onCreationCompleted: {
        megler.freeSpaceFound.connect(found);
        megler.freeSpaceAt.connect(at);
        megler.freeSpaceDone.connect(done);
        look();
    }
}
