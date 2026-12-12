#pragma once

#include <maya/MArgList.h>
#include <maya/MPxCommand.h>
#include <maya/MSyntax.h>

// cmds.getRigTemplateSchema()
//   -> JSON text: everything a tool that edits rig templates should not copy. "modules" holds each buildable module type with its
//   current "moduleVersion", its "args" (key, kind, required, default, range, choices, needs, forbiddenWith, tip) and whether its
//   "portsComplete"; the rest are the key sets of each template section, the control shapes, constraint and collision types, the
//   pose solver modes, kernels and metrics, the remap interpolations, the sides and the naming form (core/TemplateSchema).
// cmds.getRigTemplateSchema(moduleType="Ribbon", moduleArgs='{"joints": [...]}')
//   -> JSON text: {"ports": [{name, side, role, tag, matrixOnly}]}, the child plugs and sockets a module of that type has with those args,
//   plugs first. The ports change with the args (a Ribbon's form, a chain's joint count), so they are asked for per module. moduleArgs
//   defaults to {}. An unknown moduleType or text that is not a JSON object is an error.
// Reads no scene and no file, so it is a query: not undoable.
class GetRigTemplateSchemaCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.validateRigTemplate(template=text)
//   -> JSON text: {"errors": [{"where", "message"}], "warnings": [...]}. The template is the JSON text itself, not a path.
//   Runs the read-phase checks that need no scene (maya/shared/TemplateCheck): the format and keys, module names and fields, every
//   module's moduleArgs and every parentStructure entry against the schema's ports. A joint that is not marked and the checks that read the
//   skeleton wait for createRigFromTemplate, so an empty result does not promise the build succeeds. Text that is not JSON is one error,
//   not a command failure. Query only, so not undoable.
class ValidateRigTemplateCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};
