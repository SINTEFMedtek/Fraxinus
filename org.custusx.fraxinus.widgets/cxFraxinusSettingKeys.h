/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/
#ifndef CXFRAXINUSSETTINGKEYS_H
#define CXFRAXINUSSETTINGKEYS_H

#include <QString>

namespace cx
{

/** Keys of the Fraxinus settings shared by the widgets and the workflow states */
namespace FraxinusSettingKeys
{
/// Show cartilage rings and the membranous wall in the fly-through view
inline QString airwayWallDetail()
{
	return "Fraxinus/airwayWallDetail";
}
}

} // namespace cx

#endif // CXFRAXINUSSETTINGKEYS_H
