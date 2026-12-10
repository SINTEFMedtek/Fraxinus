#!/usr/bin/env python

import sys

import cx.build.cxComponents
import cx.build.cxComponentAssembly
from . import cxPublicComponents
import cx.build.cxInstallData
import cx.utils.cxSSH
from . import cxCustusXFinder
from . import cxRepoHandler

class PrivateControlData(cx.build.cxInstallData.Common):
    def __init__(self):
        ''
        super(PrivateControlData, self).__init__()
        
        
        self.main_repo_folder = cxCustusXFinder.RepoLocations().getPrivateRepoPath()
        self.main_branch = cxRepoHandler.getBranchForRepo(self.main_repo_folder, fallback='master')
        user = "custusx"
        server = "a43-p1-web005.sintef.no"
        self.publish_release_target                 = cx.utils.cxSSH.RemoteServerID(server, "uploads/fraxinus/releases", user)
        self.publish_developer_documentation_target = cx.utils.cxSSH.RemoteServerID(server, "uploads/fraxinus/developer_doc", user)
        self.publish_user_documentation_target      = cx.utils.cxSSH.RemoteServerID(server, "uploads/fraxinus/user_doc", user)
        self.publish_coverage_info_target           = cx.utils.cxSSH.RemoteServerID(server, "uploads/fraxinus/gcov", user)
        if self.git_use_https:
            self.gitrepo_open_site_base = "https://gitlab.sintef.no/custusx"
        else:
            self.gitrepo_open_site_base = "git@gitlab.sintef.no:custusx"
        self.gitrepo_main_site_base = self.gitrepo_open_site_base

        self.system_base_name = "Fraxinus"

class LibraryAssembly(cx.build.cxComponentAssembly.LibraryAssembly):
    '''
    Contains all components
    '''
    def __init__(self):
        ''
        controlData = PrivateControlData()
        # IGSTK only with --igstk: read before the components are chosen, then reset so that
        # the parser registers --igstk (not --skip_igstk). The parser sets it again. As cxInstaller.py.
        controlData.mBuildIGSTK = '--igstk' in sys.argv
        super(LibraryAssembly, self).__init__(controlData)
        controlData.mBuildIGSTK = False

        self.addComponent(cxPublicComponents.Fraxinus())
        self.libraries.remove(self.custusx)
        self.addComponent(self.custusx)

        
        


