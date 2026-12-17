#include<common/game.hpp>
#include<algorithm>

void Game::Init() {
	//gpu = GPU(/*NOW_MODEL + std::string(".obj")*/);
}
void Game::Launch() {
	gpu.obj->PrepareRender();
}
void Game::Pause() {}
void Game::Resume() {}
void Game::ReadSaveFile(std::ifstream& file_stream) {}
void Game::WriteSaveFile(std::ofstream& file_stream) {}
void Game::Render() {
	camera::ComputeMatricesFromInputs();
	gpu.obj->PrepareRender();
	gpu.Send();
	gpu.Dispatch();
}
void Game::Advance(std::chrono::nanoseconds timespan) {
	if (timespan.count() <= 0)return;
	double remaining = std::min(timespan.count() / 1000000000.0, 0.05);
	while (remaining > 1e-9) {
		gpu.obj->ResetForces();
		gpu.obj->ComputeForces();
		const double dt = std::min(remaining, std::max(gpu.obj->GetMaxSafeDt(remaining), 1e-6));
		gpu.obj->UpdateVelocity(dt);
		gpu.obj->UpdatePosition(dt);
		remaining -= dt;
	}
}
void Game::ReceiveKey(Keys key) {
	switch (key) {
	/*case Keys::D1:
		light.x += 1.0f; break;
	case Keys::D2:
		light.x -= 1.0f; break;
	case Keys::D3:
		light.y += 1.0f; break;
	case Keys::D4:
		light.y -= 1.0f; break;
	case Keys::D5:
		light.z += 1.0f; break;
	case Keys::D6:
		light.z -= 1.0f; break;*/
	case Keys::F1:break;
	case Keys::F2:break;
	case Keys::F3:break;
	case Keys::F4:break;
	case Keys::F5:break;
	case Keys::F6:break;
	case Keys::F7:break;
	}
}
