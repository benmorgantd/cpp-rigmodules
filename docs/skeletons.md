# Skeleton files

A skeleton file describes a skeleton's marked joints and carries its **skeleton hash**. Two skeletons are the same when their hashes match. A rig, its looks (meshes and skin weights) and its animation are made against one skeleton, so the hash is how a tool tells whether they still belong together (D54, `design/rigs-and-looks.md`).

The file is the only stored form of a skeleton. There is no Maya scene beside it: `saveRigSkeleton` writes the file from joints, and `loadRigSkeleton` creates the joints from the file.

The rig build stamps the same hash on the rig root (`skeletonHash`, from the joints it was given), and it goes into weight files and the `meta` of poses and animations ([commands.md](commands.md#createrigfromtemplate)). A hash that differs is a status and never an error (D70): a weight file or a look made for another skeleton is marked stale, and [`setRigLook`](looks.md#when-things-changed) reports it.

A skeleton can be made from placement guides instead of placed by hand: [`createRigSkeletonFromGuides`](commands.md#createrigskeletonfromguides) writes the joints in a namespace, and `saveRigSkeleton` saves them ([guides.md](guides.md)).

## What makes two skeletons the same

Markers are not part of it: they live in their own [markers file](markers.md) with their own hash, so moving a heel pivot does not mark a weight file or a look stale (D73). It changes how a foot rolls, so the rig, poses and animations carry the markers hash instead.

The hash covers every marked joint the save is given, marker joints included (joints marked `export: false`), and for each one:

- its markup: side, usage, `export` and `skin`
- its name, without a namespace
- its parent: the nearest ancestor among the given joints, by markup
- its rotate order
- its rest matrix relative to that parent

Rest matrix values are rounded to steps of 0.0001 before hashing. Float noise from a save, or a joint moved back to exactly where it was, gives back the same hash. Any change above that step makes another skeleton.

The hash is deterministic: the same joints always give the same hash, whatever order they are passed in. Undoing a change, or reverting the file, gives back the old hash. Display settings, colours, labels and anything else not in the list above leave it alone.

Rest matrices are local, so moving a joint changes its own entry and nothing below it. A group or other transform between two marked joints folds into the child's rest matrix.

## Saving

```python
joints = cmds.ls("skel:*", type="joint")
cmds.saveRigSkeleton(*joints, file="C:/assets/hero/skeletons/body/skeleton.json")
# Returns "727fc558f44954b9", the skeleton hash
```

The joints should be at rest: the file records them as they are. Every joint of the skeleton must be marked, because the file holds marked joints only and an unmarked joint would be lost. The full command reference is in [commands.md](commands.md#saverigskeleton).

## Loading

```python
joints = cmds.loadRigSkeleton(file="C:/assets/hero/skeletons/body/skeleton.json", namespace="hero_body")
# Returns ["hero_body:a_00_M_JNT", "hero_body:b_00_M_JNT", "hero_body:c_00_M_JNT"]
```

The joints are created at rest, parented and marked, in the namespace. Saving them again writes the same file and the same hash, and a rig built on them stamps that hash. The full command reference is in [commands.md](commands.md#loadrigskeleton).

A load gives back what the file holds and nothing else:

- **The rest goes into `translate`, `jointOrient`, `scale` and `shear`, and `rotate` is zero.** A skeleton saved with values on `rotate` comes back with them in `jointOrient`: the same rest and the same hash.
- **`segmentScaleCompensate` is off,** so a joint's local matrix is exactly its `restLocal`.
- **A group between two joints is gone.** It was folded into the child's rest when the file was saved.
- **Nothing else comes back:** joint radius, draw style, colour, labels, preferred angles, limits and custom attributes are not in the file.

The stored `skeletonHash` is not trusted. The hash is recomputed from the joints, and a file whose stored value differs (a hand edit, a merge) loads with a warning. The next save writes the right one.

## File format

The file for a three-joint chain: `a_00_M_JNT` at the origin, `b_00_M_JNT` 2 units up under it, and `c_00_M_JNT` 2 units further up under `b_00_M_JNT`.

```json
{
    "formatVersion": 1,
    "skeletonHash": "727fc558f44954b9",
    "joints": [
        {"markup": ["Center", "a"], "export": true, "skin": true, "name": "a_00_M_JNT", "parent": null, "rotateOrder": "xyz", "restLocal": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]},
        {"markup": ["Center", "b"], "export": true, "skin": true, "name": "b_00_M_JNT", "parent": ["Center", "a"], "rotateOrder": "xyz", "restLocal": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 2, 0, 1]},
        {"markup": ["Center", "c"], "export": true, "skin": true, "name": "c_00_M_JNT", "parent": ["Center", "b"], "rotateOrder": "xyz", "restLocal": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 2, 0, 1]}
    ]
}
```

| Key | Meaning |
|---|---|
| `formatVersion` | 1 |
| `skeletonHash` | The hash: 16 lowercase hex digits |
| `joints` | One line per joint, sorted by side then usage, so an edit to one joint is a one-line diff |
| `markup` | `[side, usage]` |
| `export`, `skin` | The joint markup's flags |
| `name` | The joint's name without its namespace |
| `parent` | The parent's `[side, usage]`, or `null` for a joint with no marked ancestor among the saved joints |
| `rotateOrder` | `xyz`, `yzx`, `zxy`, `xzy`, `yxz` or `zyx` |
| `restLocal` | The rest matrix relative to the parent's (the world matrix when `parent` is `null`), 16 numbers row by row with translation in the last row, as Maya's `MMatrix`. Written exactly. Only the hash rounds |

The hash feeds, in this order: the joint count, then for each joint in file order its side, usage, `export`, `skin`, name, whether it has a parent, the parent's side and usage, the rotate order's index in the list above, and the 16 `restLocal` values each divided by 0.0001 and rounded half away from zero to a 64-bit integer. The algorithm is 64-bit FNV-1a, with each number as little-endian bytes and each string as its length then its bytes. Changing any of this would change every stamped hash, so it is fixed.
