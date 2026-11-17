/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 *
 * hvifrender: renders HVIF icon files with Haiku's own icon library, to
 * check the output of tools/svg2hvif.py. A development tool built and run on
 * Haiku by tools/hvif-render.sh; nothing built or shipped depends on it.
 *
 * Build (on Haiku): g++ -O2 -o hvifrender hvifrender.cpp -lbe -ltranslation
 *
 * Usage:
 *   hvifrender icon <file.hvif> <size> <out.png>
 *       BIconUtils::GetVectorIcon into a size x size B_RGBA32 bitmap,
 *       written as PNG through the Translation Kit.
 *   hvifrender stack <size> <out.png> <layer.hvif>...
 *       Renders each layer at size and draws them in order with B_OP_ALPHA
 *       into one offscreen view (as the Deskbar replicant would layer an
 *       envelope and a badge), written as PNG.
 * Needs a running app_server (a desktop session; works over ssh). Exit
 * status 0 on success, 1 on a load or render error, 2 on a usage error.
 */

#include <Application.h>
#include <Bitmap.h>
#include <BitmapStream.h>
#include <File.h>
#include <IconUtils.h>
#include <TranslatorRoster.h>
#include <TranslatorFormats.h>
#include <View.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static BBitmap*
load_icon(const char* path, int size)
{
	BFile file(path, B_READ_ONLY);
	off_t length;
	if (file.InitCheck() != B_OK || file.GetSize(&length) != B_OK) {
		fprintf(stderr, "%s: cannot open\n", path);
		return NULL;
	}
	uint8* data = (uint8*)malloc(length);
	if (file.Read(data, length) != length) {
		fprintf(stderr, "%s: short read\n", path);
		free(data);
		return NULL;
	}
	BBitmap* bitmap = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
	status_t status = BIconUtils::GetVectorIcon(data, length, bitmap);
	free(data);
	if (status != B_OK) {
		fprintf(stderr, "%s: GetVectorIcon failed: %s\n", path, strerror(status));
		delete bitmap;
		return NULL;
	}
	return bitmap;
}


static bool
write_png(BBitmap* bitmap, const char* path)
{
	BBitmapStream stream(bitmap);
	BFile out(path, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = BTranslatorRoster::Default()->Translate(&stream, NULL,
		NULL, &out, B_PNG_FORMAT);
	BBitmap* detached;
	stream.DetachBitmap(&detached);
	if (status != B_OK) {
		fprintf(stderr, "%s: PNG translation failed: %s\n", path, strerror(status));
		return false;
	}
	return true;
}


int
main(int argc, char** argv)
{
	BApplication app("application/x-vnd.Druware-EmHvifRender-dev");

	if (argc == 5 && strcmp(argv[1], "icon") == 0) {
		BBitmap* bitmap = load_icon(argv[2], atoi(argv[3]));
		if (bitmap == NULL || !write_png(bitmap, argv[4]))
			return 1;
		delete bitmap;
		return 0;
	}

	if (argc >= 5 && strcmp(argv[1], "stack") == 0) {
		int size = atoi(argv[2]);
		BRect frame(0, 0, size - 1, size - 1);
		BBitmap* canvas = new BBitmap(frame, B_RGBA32, true);
		memset(canvas->Bits(), 0, canvas->BitsLength());
		BView* view = new BView(frame, "canvas", B_FOLLOW_NONE, 0);
		canvas->AddChild(view);
		canvas->Lock();
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		for (int i = 4; i < argc; i++) {
			BBitmap* layer = load_icon(argv[i], size);
			if (layer == NULL)
				return 1;
			view->DrawBitmap(layer, BPoint(0, 0));
			view->Sync();
			delete layer;
		}
		canvas->RemoveChild(view);
		canvas->Unlock();
		delete view;
		return write_png(canvas, argv[3]) ? 0 : 1;
	}

	fprintf(stderr, "usage: hvifrender icon <file> <size> <out.png>\n"
		"       hvifrender stack <size> <out.png> <layer>...\n");
	return 2;
}
