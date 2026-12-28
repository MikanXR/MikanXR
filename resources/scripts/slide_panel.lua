-- SPDX-AI-Disclosure: ai-generated
-- SPDX-AI-Provider: Anthropic

-- Raises a panel showing a web page out of the ground, and pages through it.
--
-- The panel is a quad shape whose graph draws a browser texture source. Parent
-- the quad to an anchor placed where the raised panel stands: this script moves
-- only the quad's height under that anchor. The panel is disabled while it is
-- down, so start it disabled in the project.
--
-- Next and Prev press a key on the page, which is how a slide deck steps.
--
-- Routes to add in the HTTP Triggers panel, one Stream Deck button each:
--   slides/show -> Show
--   slides/hide -> Hide
--   slides/next -> Next
--   slides/prev -> Prev

local easing = require("easing")

local SlidePanel = ScriptBehavior:extend("SlidePanel")

function SlidePanel:init()
	self.panel = ComponentRef("QuadShapeComponent")
	self.browser = ComponentRef("CEFTextureSourceComponent")

	-- The quad's height under its parent while raised, and how far below that
	-- it starts and ends, in meters. The drop has to put the whole panel under
	-- whatever hides it.
	self.raised_height = 0.0
	self.drop_distance = 0.5

	self.show_seconds = 1.2
	self.hide_seconds = 0.8

	self.next_key = "Right"
	self.prev_key = "Left"

	self._moving = false
end

local function set_height(panel, height)
	local position = panel.relativePosition
	panel.relativePosition = Vec3f(position.x, height, position.z)
end

-- Ease the panel between two heights, then run on_done
function SlidePanel:slide(from_height, to_height, seconds, ease, on_done)
	self._moving = true
	local start_time = ScriptContext.getTimeSeconds()

	start_coroutine(function()
		while self.panel ~= nil do
			local elapsed = ScriptContext.getTimeSeconds() - start_time
			if elapsed >= seconds then
				set_height(self.panel, to_height)
				break
			end
			set_height(self.panel, ease(elapsed, from_height, to_height - from_height, seconds))
			wait_next_frame()
		end

		if on_done ~= nil and self.panel ~= nil then
			on_done()
		end
		self._moving = false
	end)
end

function SlidePanel:require_panel()
	if self.panel == nil then
		error("SlidePanel: pick the panel's quad shape in the script panel")
	end
end

function SlidePanel:HttpTrigger_Show(args)
	self:require_panel()
	-- A press during a move, or with the panel already up, changes nothing
	if self._moving or not self.panel.isDisabled then
		return
	end

	local lowered_height = self.raised_height - self.drop_distance
	set_height(self.panel, lowered_height)
	self.panel.isDisabled = false
	self:slide(lowered_height, self.raised_height, self.show_seconds, easing.outCubic)
end

function SlidePanel:HttpTrigger_Hide(args)
	self:require_panel()
	if self._moving or self.panel.isDisabled then
		return
	end

	local lowered_height = self.raised_height - self.drop_distance
	self:slide(self.raised_height, lowered_height, self.hide_seconds, easing.inCubic, function()
		self.panel.isDisabled = true
	end)
end

function SlidePanel:press(key)
	if self.browser == nil then
		error("SlidePanel: pick the panel's browser source in the script panel")
	end
	if not self.browser:sendKey(key) then
		error(string.format("SlidePanel: the page took no '%s' key press", key))
	end
end

function SlidePanel:HttpTrigger_Next(args)
	self:press(self.next_key)
end

function SlidePanel:HttpTrigger_Prev(args)
	self:press(self.prev_key)
end

function SlidePanel:Trigger_Show(args)
	self:HttpTrigger_Show(args)
end

function SlidePanel:Trigger_Hide(args)
	self:HttpTrigger_Hide(args)
end

function SlidePanel:Trigger_Next(args)
	self:HttpTrigger_Next(args)
end

function SlidePanel:Trigger_Prev(args)
	self:HttpTrigger_Prev(args)
end

return SlidePanel
