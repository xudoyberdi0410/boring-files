/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VBDQUICKPREVIEW_H
#define VBDQUICKPREVIEW_H

#include <KFileItem>

#include <QDialog>
#include <QPointer>

class KJob;
class KSqueezedTextLabel;
class MediaWidget;
class PixmapViewer;
class QLabel;
class QPlainTextEdit;
class QStackedLayout;
class QTimer;

namespace KParts
{
class ReadOnlyPart;
}

namespace KSyntaxHighlighting
{
class SyntaxHighlighter;
}

/**
 * VBD: a window that shows what is in a file without opening it: a picture, a video, a sound, a text or a document. Of all
 * other files it shows the thumbnail or the icon.
 *
 * Space and Escape close it, Enter opens the file. The arrow keys go to the next file. The window belongs to the main window
 * and is only hidden when it is closed.
 */
class VbdQuickPreview : public QDialog
{
    Q_OBJECT

public:
    explicit VbdQuickPreview(QWidget *parent);
    ~VbdQuickPreview() override;

    /** Shows the first of \a items. With more than one the arrow keys go through them. */
    void setItems(const KFileItemList &items);

    /** The file that is shown. */
    KFileItem item() const;

Q_SIGNALS:
    void openRequested(const KFileItem &item);

    /** An arrow key was pressed while there is only one item, so the list of files has to go to another one. */
    void arrowPressed(int key);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    friend class VbdQuickPreviewTest;

    enum Page {
        PicturePage, // also the video and the sound
        TextPage,
        DocumentPage,
    };

    void addHeader(QLayout *layout);
    void addPages(QLayout *layout);

    /** Handles \a key. Returns false if the window has no use for it. */
    bool pressKey(int key, bool isRepeated);

    /** Shows the item number \a index: its name at once, its contents a moment later. */
    void showItem(int index);
    void showDetails();
    void loadContents();
    /** Stops everything that is loading or playing. */
    void stop();

    void loadPicture();
    void loadMedia(bool isVideo);
    void loadText();
    /** Returns false if there is no program part that can show the item. */
    bool loadDocument();
    void showText(const QByteArray &data, bool isWhole);

    KFileItemList m_items;
    int m_index = 0;
    QStringList m_facts; // what the line below the name says about the contents, for example the size of a picture
    bool m_enterIsUsed = false; // a field in the window has handled the key that is pressed now
    int m_generation = 0; // changes with every item, answers for a former one are dropped

    KSqueezedTextLabel *m_name;
    KSqueezedTextLabel *m_details;
    QWidget *m_open;
    QStackedLayout *m_pages;
    PixmapViewer *m_picture;
    MediaWidget *m_media;
    QPlainTextEdit *m_text;
    QLabel *m_textNote;
    KSyntaxHighlighting::SyntaxHighlighter *m_highlighter = nullptr;
    QWidget *m_documentPage;
    QPointer<KParts::ReadOnlyPart> m_document;

    QTimer *m_loadTimer;
    QTimer *m_outdatedTimer;
    QTimer *m_resizeTimer;
    QSize m_pictureSize; // the size that the thumbnail was asked for
    QPointer<KJob> m_pictureJob;
    QPointer<KJob> m_folderJob;
};

#endif
