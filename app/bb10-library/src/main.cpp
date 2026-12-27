/*
 * Megler on BlackBerry 10: the library app -- Android apps added from APKs and bundles, each made an app of its own on the
 * home screen, and Megler's settings -- as the W10M shell's library is there (megler-w10m app/Megler). Cascades, BB10's
 * own toolkit, draws its screens (assets/*.qml); src/Library.cpp is what they show and do.
 */
#include <bb/cascades/AbstractPane>
#include <bb/cascades/Application>
#include <bb/cascades/QmlDocument>
#include <bb/cascades/ThemeSupport>
#include <bb/cascades/VisualStyle>
#include <bb/cascades/pickers/FilePicker>
#include <bb/cascades/pickers/FilePickerMode>
#include <bb/cascades/pickers/FilePickerViewMode>
#include <bb/cascades/pickers/FileType>

#include <QtDeclarative>

#include "Library.hpp"

using namespace bb::cascades;

Q_DECL_EXPORT int main(int argc, char **argv)
{
    Application app(argc, argv);
    qmlRegisterType<pickers::FilePicker>("bb.cascades.pickers", 1, 0, "FilePicker");
    qmlRegisterUncreatableType<pickers::FilePickerMode>("bb.cascades.pickers", 1, 0, "FilePickerMode", "an enum");
    qmlRegisterUncreatableType<pickers::FilePickerViewMode>("bb.cascades.pickers", 1, 0, "FilePickerViewMode", "an enum");
    qmlRegisterUncreatableType<pickers::FileType>("bb.cascades.pickers", 1, 0, "FileType", "an enum");

    Library *library = new Library(&app);
    /* Megler's own look follows its theme setting (dark when apps are told night), as on W10M. */
    if (library->setting("megler.night") == "1") app.themeSupport()->setVisualStyle(VisualStyle::Dark);
    else app.themeSupport()->setVisualStyle(VisualStyle::Bright);
    QmlDocument *qml = QmlDocument::create("asset:///main.qml").parent(&app);
    qml->setContextProperty("megler", library);
    AbstractPane *root = qml->createRootObject<AbstractPane>();
    app.setScene(root);
    return Application::exec();
}
