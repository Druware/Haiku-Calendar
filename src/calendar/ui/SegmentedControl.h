/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SEGMENTED_CONTROL_H
#define SEGMENTED_CONTROL_H


// The Day, Week, Month, Year control of the toolbar (section 2.1 of
// docs/design/calendar-app.md, package CA-6): a row of segments drawn with
// be_control_look as buttons that touch, exactly one of them on. Value()
// is the index of the segment that is on. A click on a segment, or Left
// and Right while the control has the focus, turns that segment on and
// invokes the control's message (with "be:value"); SetValue does not
// invoke. The control's label is the label of the segment that is on, so
// that whoever reads the control by its name (the test hook) sees which
// one it is.


#include <vector>

#include <Control.h>
#include <String.h>


class SegmentedControl : public BControl {
public:
								SegmentedControl(const char* name,
									BMessage* message);
	virtual						~SegmentedControl();

			void				AddSegment(const char* label);
			int32				CountSegments() const;
			const char*			SegmentLabel(int32 index) const;

	// The segment under a point of the control's bounds, or -1.
			int32				SegmentAt(BPoint where) const;
			BRect				SegmentFrame(int32 index) const;

	// Clamped to the segments; with none, the value stays 0.
	virtual	void				SetValue(int32 value);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				FrameResized(float width, float height);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	void				GetPreferredSize(float* width,
									float* height);

private:
			float				_SegmentWidth() const;
			void				_Select(int32 index, bool invoke);

			std::vector<BString> fLabels;
};


#endif	// SEGMENTED_CONTROL_H
