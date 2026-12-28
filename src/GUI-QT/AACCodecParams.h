/******************************************************************************\
 *
 * Copyright (c) 2012-2013
 *
 * Author(s):
 *  David Flamand, Julian Cable
 *
 * Description:
 *  See AACCodecParams.cpp
 *
 ******************************************************************************
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later 
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT 
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more 
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc., 
 * 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
\******************************************************************************/
#pragma once
#include <QDialog>
#include "ui_AACCodecParams.h"
#include "../Parameter.h"
#include "../util/Settings.h"

class AACCodecParams : public QDialog, public Ui_AACCodecParams
{
	Q_OBJECT

public:
    explicit AACCodecParams(CSettings&, QWidget* parent = nullptr);
    ~AACCodecParams() override;
    void Toggle();
    void Refresh(const CAudioParam&, bool modeE);
    void Show(bool bShow);

    struct Capabilities {
        bool stereo, sbr, ps;
    };
    static Capabilities capabilities();

signals:
    void parametersChanged(const CAudioParam& audio);

private:
    CSettings& Settings;
    CAudioParam audio;
    bool modeE = false;
    const Capabilities supported;
    void applyEdit();
    void updateControls();
	bool			bWasVisible;
	int				iLastXPosition;
	int				iLastYPosition;
	bool			bLastPositionValid;
	void			GetDialogPosition(void);
    void reject() override;
};
