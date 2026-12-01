"""The CMU ASF/AMC import into a Maya skeleton that the author checked animates correctly.

It is the reference for `rigmodules.mocap.asfamc`: `make_oracle.py` runs it in mayapy and records the joints' world
matrices, which tests/maya/concepts/test_mocap.py compares the plain Python reader with. It is not part of the
package, imports Maya, and is kept as it was written. Run in a Maya session:

    create_skeleton_from_asf(asf_path)
    animate_skeleton_from_amc(amc_path)
"""

import math
import maya.cmds as cmds


def create_skeleton_from_asf(asf_path):
    """Parse a CMU .asf file and build the corresponding joint hierarchy in Maya."""
    angle_unit = "deg"
    root_order = ["TX", "TY", "TZ", "RX", "RY", "RZ"]
    root_axis_order = "XYZ"
    root_pos = [0.0, 0.0, 0.0]
    root_ori = [0.0, 0.0, 0.0]

    bones = {}
    children_map = {}
    parent_map = {}

    section = None
    current_bone = None

    with open(asf_path, "r", encoding="utf-8", errors="ignore") as f:
        for raw_line in f:
            line = raw_line.split("#", 1)[0].strip()
            if not line:
                continue

            if line.startswith(":"):
                sec_name = line[1:].strip().split()[0].lower()
                section = sec_name if sec_name in ("units", "root", "bonedata", "hierarchy") else None
                continue

            if section == "units":
                tokens = line.split()
                if tokens[0].lower() == "angle" and len(tokens) > 1:
                    angle_unit = tokens[1].lower()

            elif section == "root":
                tokens = line.split()
                key = tokens[0].lower()
                if key == "order":
                    root_order = [t.upper() for t in tokens[1:]]
                elif key == "axis" and len(tokens) > 1:
                    root_axis_order = tokens[1].upper()
                elif key == "position" and len(tokens) >= 4:
                    root_pos = [float(v) for v in tokens[1:4]]
                elif key == "orientation" and len(tokens) >= 4:
                    root_ori = [float(v) for v in tokens[1:4]]

            elif section == "bonedata":
                if line == "begin":
                    current_bone = {
                        "name": "",
                        "direction": [0.0, 0.0, 0.0],
                        "length": 0.0,
                        "axis": [0.0, 0.0, 0.0],
                        "axis_order": "XYZ",
                        "dof": [],
                    }
                elif line == "end":
                    if current_bone and current_bone["name"]:
                        bones[current_bone["name"]] = current_bone
                    current_bone = None
                elif current_bone is not None:
                    tokens = line.split()
                    key = tokens[0].lower()
                    if key == "name" and len(tokens) > 1:
                        current_bone["name"] = tokens[1]
                    elif key == "direction" and len(tokens) >= 4:
                        current_bone["direction"] = [float(v) for v in tokens[1:4]]
                    elif key == "length" and len(tokens) >= 2:
                        current_bone["length"] = float(tokens[1])
                    elif key == "axis" and len(tokens) >= 4:
                        current_bone["axis"] = [float(v) for v in tokens[1:4]]
                        current_bone["axis_order"] = tokens[4].upper() if len(tokens) > 4 else "XYZ"
                    elif key == "dof":
                        current_bone["dof"] = [t.lower() for t in tokens[1:]]

            elif section == "hierarchy":
                if line in ("begin", "end"):
                    continue
                tokens = line.split()
                p_name = tokens[0]
                c_names = tokens[1:]
                children_map[p_name] = c_names
                for c_name in c_names:
                    parent_map[c_name] = p_name

    # Build world positions and local-to-world orientation matrices C_i
    world_start = {"root": tuple(root_pos)}
    world_end = {"root": tuple(root_pos)}
    world_rot = {}

    # Compute root orientation matrix
    mat = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
    for ax_char, ang in zip(root_axis_order, root_ori):
        rad = math.radians(ang) if angle_unit == "deg" else ang
        c, s = math.cos(rad), math.sin(rad)
        if ax_char == "X":
            r = [[1.0, 0.0, 0.0], [0.0, c, -s], [0.0, s, c]]
        elif ax_char == "Y":
            r = [[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]]
        else:
            r = [[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]
        mat = [
            [sum(r[row][k] * mat[k][col] for k in range(3)) for col in range(3)]
            for row in range(3)
        ]
    world_rot["root"] = mat

    traversal = []
    queue = ["root"]
    while queue:
        curr = queue.pop(0)
        for child in children_map.get(curr, []):
            b = bones[child]
            s_pos = world_end[curr]
            d = b["direction"]
            length = b["length"]
            e_pos = (
                s_pos[0] + d[0] * length,
                s_pos[1] + d[1] * length,
                s_pos[2] + d[2] * length,
            )
            world_start[child] = s_pos
            world_end[child] = e_pos

            c_mat = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
            for ax_char, ang in zip(b["axis_order"], b["axis"]):
                rad = math.radians(ang) if angle_unit == "deg" else ang
                c, s = math.cos(rad), math.sin(rad)
                if ax_char == "X":
                    r = [[1.0, 0.0, 0.0], [0.0, c, -s], [0.0, s, c]]
                elif ax_char == "Y":
                    r = [[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]]
                else:
                    r = [[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]
                c_mat = [
                    [sum(r[row][k] * c_mat[k][col] for k in range(3)) for col in range(3)]
                    for row in range(3)
                ]
            world_rot[child] = c_mat

            traversal.append(child)
            queue.append(child)

    rot_order_map = {"xyz": 0, "yzx": 1, "zxy": 2, "xzy": 3, "yxz": 4, "zyx": 5}

    # Create root joint
    cmds.select(clear=True)
    root_jnt = cmds.ls(cmds.joint(name="root", position=world_start["root"]), long=True)[0]
    r0 = world_rot["root"]
    sy = max(-1.0, min(1.0, -r0[2][0]))
    ry_rad = math.asin(sy)
    if abs(sy) < 0.999999:
        rx_rad = math.atan2(r0[2][1], r0[2][2])
        rz_rad = math.atan2(r0[1][0], r0[0][0])
    else:
        rz_rad = 0.0
        rx_rad = math.atan2(r0[0][1], r0[0][2]) if sy <= -0.999999 else math.atan2(-r0[0][1], -r0[0][2])

    root_rot_axes = "".join(ch[1].lower() for ch in root_order if ch.startswith("R"))
    cmds.setAttr(f"{root_jnt}.rotateOrder", rot_order_map.get(root_rot_axes, 0))
    cmds.setAttr(f"{root_jnt}.jointOrient", math.degrees(rx_rad), math.degrees(ry_rad), math.degrees(rz_rad))
    cmds.addAttr(root_jnt, longName="asfDof", dataType="string")
    cmds.setAttr(f"{root_jnt}.asfDof", " ".join(root_order), type="string")

    created_joints = {"root": root_jnt}

    # Create all child joints with parent-relative translations and jointOrients
    for bone_name in traversal:
        p_name = parent_map[bone_name]
        p_jnt = created_joints[p_name]
        c_p = world_rot[p_name]
        c_c = world_rot[bone_name]

        dw = (
            world_start[bone_name][0] - world_start[p_name][0],
            world_start[bone_name][1] - world_start[p_name][1],
            world_start[bone_name][2] - world_start[p_name][2],
        )
        # Local translation = C_parent^T * dw
        tx = c_p[0][0] * dw[0] + c_p[1][0] * dw[1] + c_p[2][0] * dw[2]
        ty = c_p[0][1] * dw[0] + c_p[1][1] * dw[1] + c_p[2][1] * dw[2]
        tz = c_p[0][2] * dw[0] + c_p[1][2] * dw[1] + c_p[2][2] * dw[2]

        # Relative jointOrient matrix R_jo = C_parent^T * C_child
        r_jo = [
            [sum(c_p[k][row] * c_c[k][col] for k in range(3)) for col in range(3)]
            for row in range(3)
        ]
        sy = max(-1.0, min(1.0, -r_jo[2][0]))
        ry_rad = math.asin(sy)
        if abs(sy) < 0.999999:
            rx_rad = math.atan2(r_jo[2][1], r_jo[2][2])
            rz_rad = math.atan2(r_jo[1][0], r_jo[0][0])
        else:
            rz_rad = 0.0
            rx_rad = (
                math.atan2(r_jo[0][1], r_jo[0][2])
                if sy <= -0.999999
                else math.atan2(-r_jo[0][1], -r_jo[0][2])
            )

        cmds.select(p_jnt, replace=True)
        jnt = cmds.ls(cmds.joint(name=bone_name), long=True)[0]

        dof_list = bones[bone_name]["dof"]
        rot_axes = "".join(ch[1] for ch in dof_list if ch.startswith("r"))
        cmds.setAttr(f"{jnt}.rotateOrder", rot_order_map.get(rot_axes, 0))
        cmds.setAttr(f"{jnt}.jointOrient", math.degrees(rx_rad), math.degrees(ry_rad), math.degrees(rz_rad))
        cmds.setAttr(f"{jnt}.translate", tx, ty, tz)
        cmds.setAttr(f"{jnt}.rotate", 0.0, 0.0, 0.0)

        cmds.addAttr(jnt, longName="asfDof", dataType="string")
        cmds.setAttr(f"{jnt}.asfDof", " ".join(dof_list), type="string")

        created_joints[bone_name] = jnt

        # Add an end-effector tip joint on leaf bones so terminal segments render in Maya
        if not children_map.get(bone_name):
            dw_end = (
                world_end[bone_name][0] - world_start[bone_name][0],
                world_end[bone_name][1] - world_start[bone_name][1],
                world_end[bone_name][2] - world_start[bone_name][2],
            )
            ex = c_c[0][0] * dw_end[0] + c_c[1][0] * dw_end[1] + c_c[2][0] * dw_end[2]
            ey = c_c[0][1] * dw_end[0] + c_c[1][1] * dw_end[1] + c_c[2][1] * dw_end[2]
            ez = c_c[0][2] * dw_end[0] + c_c[1][2] * dw_end[1] + c_c[2][2] * dw_end[2]

            cmds.select(jnt, replace=True)
            end_jnt = cmds.joint(name=f"{bone_name}_end")
            cmds.setAttr(f"{end_jnt}.jointOrient", 0.0, 0.0, 0.0)
            cmds.setAttr(f"{end_jnt}.translate", ex, ey, ez)
            cmds.setAttr(f"{end_jnt}.rotate", 0.0, 0.0, 0.0)

    cmds.select(clear=True)
    return root_jnt


def animate_skeleton_from_amc(amc_path, root_joint="root", asf_path=None):
    """Apply motion capture keyframes from a CMU .amc file onto an ASF skeleton in Maya."""
    if not cmds.objExists(root_joint):
        raise ValueError(f"Root joint '{root_joint}' does not exist in the scene.")

    root_dag = cmds.ls(root_joint, long=True)[0]
    descendants = cmds.listRelatives(root_dag, allDescendents=True, type="joint", fullPath=True) or []
    joint_map = {}
    for dag in [root_dag] + descendants:
        short_name = dag.split("|")[-1].split(":")[-1]
        joint_map[short_name] = dag

    # Default CMU channel map if asfDof attribute or asf_path is not provided
    dof_map = {
        "root": ["tx", "ty", "tz", "rx", "ry", "rz"],
        "lclavicle": ["ry", "rz"],
        "rclavicle": ["ry", "rz"],
        "lradius": ["rx"],
        "rradius": ["rx"],
        "lwrist": ["ry"],
        "rwrist": ["ry"],
        "lhand": ["rx", "rz"],
        "rhand": ["rx", "rz"],
        "lfingers": ["rx"],
        "rfingers": ["rx"],
        "lthumb": ["rx", "rz"],
        "rthumb": ["rx", "rz"],
        "ltibia": ["rx"],
        "rtibia": ["rx"],
        "lfoot": ["rx", "rz"],
        "rfoot": ["rx", "rz"],
        "ltoes": ["rx"],
        "rtoes": ["rx"],
    }

    # Read DOF metadata stored on the joints by create_skeleton_from_asf
    for short_name, dag in joint_map.items():
        if cmds.attributeQuery("asfDof", node=dag, exists=True):
            raw_dof = cmds.getAttr(f"{dag}.asfDof") or ""
            dof_map[short_name] = [t.lower() for t in raw_dof.split()]

    # Optionally override DOFs directly from an .asf file
    if asf_path:
        sec = None
        curr_name = None
        with open(asf_path, "r", encoding="utf-8", errors="ignore") as f:
            for raw_line in f:
                line = raw_line.split("#", 1)[0].strip()
                if not line:
                    continue
                if line.startswith(":"):
                    sec = line[1:].strip().split()[0].lower()
                    continue
                if sec == "root":
                    tokens = line.split()
                    if tokens[0].lower() == "order":
                        dof_map["root"] = [t.lower() for t in tokens[1:]]
                elif sec == "bonedata":
                    if line in ("begin", "end"):
                        curr_name = None
                    else:
                        tokens = line.split()
                        if tokens[0].lower() == "name" and len(tokens) > 1:
                            curr_name = tokens[1]
                        elif tokens[0].lower() == "dof" and curr_name:
                            dof_map[curr_name] = [t.lower() for t in tokens[1:]]

    # Parse .amc frames
    is_radians = False
    current_frame = None
    frames_data = {}

    with open(amc_path, "r", encoding="utf-8", errors="ignore") as f:
        for raw_line in f:
            line = raw_line.split("#", 1)[0].strip()
            if not line:
                continue

            if line.startswith(":"):
                directive = line[1:].strip().upper()
                if directive == "RADIANS":
                    is_radians = True
                elif directive == "DEGREES":
                    is_radians = False
                continue

            tokens = line.split()
            if len(tokens) == 1 and tokens[0].isdigit():
                current_frame = int(tokens[0])
                frames_data[current_frame] = []
            elif current_frame is not None:
                bone_name = tokens[0]
                values = [float(v) for v in tokens[1:]]
                frames_data[current_frame].append((bone_name, values))

    channel_to_attr = {
        "tx": "translateX",
        "ty": "translateY",
        "tz": "translateZ",
        "rx": "rotateX",
        "ry": "rotateY",
        "rz": "rotateZ",
    }

    sorted_frames = sorted(frames_data.keys())

    if sorted_frames:
        cmds.currentUnit(time="120fps")

    for frame in sorted_frames:
        for bone_name, values in frames_data[frame]:
            dag = joint_map.get(bone_name)
            if not dag:
                continue
            dofs = dof_map.get(bone_name, ["rx", "ry", "rz"])
            for ch, raw_val in zip(dofs, values):
                maya_attr = channel_to_attr.get(ch)
                if not maya_attr:
                    continue
                val = math.degrees(raw_val) if (is_radians and ch.startswith("r")) else raw_val
                cmds.setKeyframe(dag, attribute=maya_attr, time=frame, value=val)

    if sorted_frames:
        cmds.playbackOptions(
            minTime=sorted_frames[0],
            maxTime=sorted_frames[-1],
            animationStartTime=sorted_frames[0],
            animationEndTime=sorted_frames[-1],
        )
        cmds.currentTime(sorted_frames[0])
