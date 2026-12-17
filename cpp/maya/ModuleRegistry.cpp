// This is the only file that includes every module header
#include "maya/ModuleRegistry.h"
#include "maya/modules/AimModule.h"
#include "maya/modules/FkChainModule.h"
#include "maya/modules/FkHierarchyModule.h"
#include "maya/modules/LayoutModule.h"
#include "maya/modules/ReverseFootModule.h"
#include "maya/modules/RibbonModule.h"
#include "maya/modules/SingleJointModule.h"
#include "maya/modules/TwoBoneIkModule.h"
#include "maya/nodes/Constraints.h"
#include "maya/nodes/Fixup.h"
#include "maya/nodes/LookRoot.h"
#include "maya/nodes/PoseSolver.h"
#include "maya/nodes/Remap.h"
#include "maya/nodes/RigRoot.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/TwoBoneIkSolve.h"

#include <vector>

namespace
{
    // The TwoBoneIk's interface, built once: the descriptor copies the two lists the scene side needs, so the module's own plan step
    // is the only place that says which controls are slot controls.
    const ModuleInterface& twoBoneIkInterface()
    {
        static const ModuleInterface moduleInterface = TwoBoneIkSolve::makeInterface();
        return moduleInterface;
    }
}

const std::vector<ModuleDescriptor>& ModuleRegistry::all()
{
    // Function-local static: built on first call (during initializePlugin),
    // after every module's static MTypeId has been constructed.
    static const std::vector<ModuleDescriptor> descriptors =
    {
        // assetRootModule (0x00219) was merged into the rig root. Its id is retired, never reused.
        {
            "rigRootModule", "RigRoot", RigRootNode::id,
            RigRootNode::creator, RigRootNode::initialize,
            {}, nullptr, nullptr, false
        },

        {
            "layoutModule", "Layout", LayoutModuleNode::id,
            LayoutModuleNode::creator, LayoutModuleNode::initialize,
            {}, nullptr, LayoutModuleNode::inverse, true   // built implicitly by RigBuild::createRig, not from JSON
        },
        {
            "fkChainModule", "FkChain", FkChainModuleNode::id,
            FkChainModuleNode::creator, FkChainModuleNode::initialize,
            {}, FkChainModuleNode::planFromJson, FkChainModuleNode::inverse, true
        },
        {
            "fkHierarchyModule", "FkHierarchy", FkHierarchyModuleNode::id,
            FkHierarchyModuleNode::creator, FkHierarchyModuleNode::initialize,
            {}, FkHierarchyModuleNode::planFromJson, FkHierarchyModuleNode::inverse, true
        },
        {
            "singleJointModule", "SingleJoint", SingleJointModuleNode::id,
            SingleJointModuleNode::creator, SingleJointModuleNode::initialize,
            {}, SingleJointModuleNode::planFromJson, SingleJointModuleNode::inverse, true
        },
        {
            "aimModule", "Aim", AimModuleNode::id,
            AimModuleNode::creator, AimModuleNode::initialize,
            {}, AimModuleNode::planFromJson, AimModuleNode::inverse, true
        },
        {
            "twoBoneIkModule", "TwoBoneIk", TwoBoneIkNode::id,
            TwoBoneIkNode::creator, TwoBoneIkNode::initialize,
            TwoBoneIkNode::argUpdateTable(), TwoBoneIkNode::planFromJson, TwoBoneIkNode::inverse, true, TwoBoneIkNode::inverseChannels(),
            nullptr, twoBoneIkInterface().slotPlugControls, twoBoneIkInterface().ownDriverLimits
        },
        {
            "ribbonModule", "Ribbon", RibbonModuleNode::id,
            RibbonModuleNode::creator, RibbonModuleNode::initialize,
            RibbonModuleNode::argUpdateTable(), RibbonModuleNode::planFromJson, RibbonModuleNode::inverse, true, RibbonModuleNode::inverseChannels()
        },
        {
            "reverseFootModule", "ReverseFoot", ReverseFootModuleNode::id,
            ReverseFootModuleNode::creator, ReverseFootModuleNode::initialize,
            {}, ReverseFootModuleNode::planFromJson, ReverseFootModuleNode::inverse, true, ReverseFootModuleNode::inverseChannels(),
            ReverseFootModuleNode::readInverseRest
        },
        {
            "rigConstraint", "RigConstraint", RigConstraintNode::id,
            RigConstraintNode::creator, RigConstraintNode::initialize,
            {}, nullptr, nullptr, false   // built by RigConstraintNode::buildFromTemplate, not as a module
        },
        {
            "rigPoseSolver", "RigPoseSolver", RigPoseSolverNode::id,
            RigPoseSolverNode::creator, RigPoseSolverNode::initialize,
            {}, nullptr, nullptr, false   // built by PoseSolverScene::build, not as a module
        },
        {
            "rigFixup", "RigFixup", RigFixupNode::id,
            RigFixupNode::creator, RigFixupNode::initialize,
            {}, nullptr, nullptr, false   // built by RigFixupNode::createFixup, not as a module
        },
        {
            "rigRemap", "RigRemap", RigRemapNode::id,
            RigRemapNode::creator, RigRemapNode::initialize,
            {}, nullptr, nullptr, false   // built by RigRemapNode::createRemap, not as a module
        },
        {
            "lookRoot", "LookRoot", LookRootNode::id,
            LookRootNode::creator, LookRootNode::initialize,
            {}, nullptr, nullptr, false   // created by setRigLook, not as a module
        }
    };
    return descriptors;
}

std::string ModuleRegistry::buildableTypes()
{
    std::string types;
    for (const ModuleDescriptor& descriptor : all())
    {
        if (descriptor.plan)
        {
            types += types.empty() ? descriptor.moduleType : std::string(", ") + descriptor.moduleType;
        }
    }
    return types;
}

const ModuleDescriptor* ModuleRegistry::find(const std::string& moduleType)
{
    for (const ModuleDescriptor& descriptor : all())
    {
        if (moduleType == descriptor.moduleType)
        {
            return &descriptor;
        }
    }
    return nullptr;
}